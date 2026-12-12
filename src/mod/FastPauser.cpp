#include "mod/FastPauser.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <optional>

#include <windows.h>

namespace sb::fast {
namespace {

using NtGetNextThreadFn = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);

constexpr LONG kStatusNoMoreEntries = static_cast<LONG>(0x8000001AL);

NtGetNextThreadFn gNtGetNextThread = nullptr;

using LdrLockLoaderLockFn   = LONG(NTAPI*)(ULONG, PULONG, PULONG_PTR);
using LdrUnlockLoaderLockFn = LONG(NTAPI*)(ULONG, ULONG_PTR);

LdrLockLoaderLockFn   gLdrLock   = nullptr;
LdrUnlockLoaderLockFn gLdrUnlock = nullptr;

// Holds the loader lock for the same reason as HeapLocks below: a new thread runs its loader
// initialisation under this lock, and suspending it there would block any later module operation.
// It is taken before the heap locks, the order the loader itself uses (it allocates while holding
// the loader lock).
class LoaderLock {
public:
    LoaderLock() noexcept {
        if (gLdrLock && gLdrUnlock && gLdrLock(0, nullptr, &mCookie) >= 0) mHeld = true;
    }
    ~LoaderLock() {
        if (mHeld) gLdrUnlock(0, mCookie);
    }
    LoaderLock(LoaderLock const&)            = delete;
    LoaderLock& operator=(LoaderLock const&) = delete;

private:
    ULONG_PTR mCookie = 0;
    bool      mHeld   = false;
};

// Holds the lock of every heap of the process while other threads are being suspended.
//
// A thread suspended while it holds a heap lock (for example a new thread allocating its TLS in
// LdrpInitializeThread) blocks every later HeapLock/HeapAlloc of the pausing thread forever. The
// hook engine locks the process heap after the pause, so such a thread hangs the game (observed
// 2026-12-12). With every heap locked by us first, no thread can be suspended inside a heap
// critical section: a thread that wants a heap lock is waiting for us, not holding it.
class HeapLocks {
public:
    HeapLocks() noexcept {
        DWORD const count = GetProcessHeaps(static_cast<DWORD>(mHeaps.size()), mHeaps.data());
        if (count == 0 || count > mHeaps.size()) return; // too many heaps: caller falls back
        for (DWORD i = 0; i < count; ++i) {
            // HeapLock fails for HEAP_NO_SERIALIZE heaps, which have no lock to hold.
            if (HeapLock(mHeaps[i])) mLocked[mCount++] = mHeaps[i];
        }
        mValid = true;
    }
    ~HeapLocks() {
        while (mCount > 0) HeapUnlock(mLocked[--mCount]);
    }
    HeapLocks(HeapLocks const&)            = delete;
    HeapLocks& operator=(HeapLocks const&) = delete;

    [[nodiscard]] bool valid() const noexcept { return mValid; }

private:
    std::array<HANDLE, 128> mHeaps{};
    std::array<HANDLE, 128> mLocked{};
    std::size_t             mCount = 0;
    bool                    mValid = false;
};

} // namespace

bool init() {
    if (auto ntdll = GetModuleHandleW(L"ntdll.dll")) {
        gNtGetNextThread = reinterpret_cast<NtGetNextThreadFn>(GetProcAddress(ntdll, "NtGetNextThread"));
        gLdrLock         = reinterpret_cast<LdrLockLoaderLockFn>(GetProcAddress(ntdll, "LdrLockLoaderLock"));
        gLdrUnlock       = reinterpret_cast<LdrUnlockLoaderLockFn>(GetProcAddress(ntdll, "LdrUnlockLoaderLock"));
    }
    return gNtGetNextThread != nullptr;
}

bool available() { return gNtGetNextThread != nullptr; }

bool suspendOtherThreads(std::vector<std::thread::id>& ids, bool lockHeaps) {
    if (!gNtGetNextThread) return false;
    static_assert(sizeof(std::thread::id) == sizeof(DWORD));

    // Nothing below may allocate from a heap while the locks are held, except a push_back past the
    // caller's reserve; that allocation would only re-enter a lock this thread already owns.
    std::optional<LoaderLock> loader;
    std::optional<HeapLocks>  locks;
    if (lockHeaps) {
        loader.emplace();
        locks.emplace();
        if (!locks->valid()) return false;
    }

    HANDLE const process = GetCurrentProcess();
    DWORD const  self    = GetCurrentThreadId();
    HANDLE       current = nullptr;
    bool         first   = true;

    for (;;) {
        HANDLE next   = nullptr;
        LONG   status = gNtGetNextThread(
            process,
            current,
            THREAD_SUSPEND_RESUME | THREAD_QUERY_LIMITED_INFORMATION,
            0,
            0,
            &next
        );
        if (current) CloseHandle(current);
        current = nullptr;
        if (status < 0) {
            // STATUS_NO_MORE_ENTRIES on the first call means this is the only thread.
            return !first || status == kStatusNoMoreEntries;
        }
        first   = false;
        current = next;

        DWORD tid = GetThreadId(next);
        if (tid == 0 || tid == self) continue;
        if (static_cast<int>(SuspendThread(next)) != -1) {
            ids.push_back(std::bit_cast<std::thread::id>(tid));
        }
    }
}

} // namespace sb::fast
