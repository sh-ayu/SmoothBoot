#include "mod/FastPauser.hpp"

#include <bit>
#include <cstdint>

#include <windows.h>

namespace sb::fast {
namespace {

using NtGetNextThreadFn = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);

constexpr LONG kStatusNoMoreEntries = static_cast<LONG>(0x8000001AL);

NtGetNextThreadFn gNtGetNextThread = nullptr;

} // namespace

bool init() {
    if (auto ntdll = GetModuleHandleW(L"ntdll.dll")) {
        gNtGetNextThread = reinterpret_cast<NtGetNextThreadFn>(GetProcAddress(ntdll, "NtGetNextThread"));
    }
    return gNtGetNextThread != nullptr;
}

bool available() { return gNtGetNextThread != nullptr; }

bool suspendOtherThreads(std::vector<std::thread::id>& ids) {
    if (!gNtGetNextThread) return false;
    static_assert(sizeof(std::thread::id) == sizeof(DWORD));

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
