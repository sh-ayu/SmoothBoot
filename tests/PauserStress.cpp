// Stress test for sb::fast::suspendOtherThreads.
//
// Reproduces the 2026-12-12 hang: threads that are suspended while holding the process heap lock
// (or the loader lock) block the pausing thread when the hook engine allocates or locks the heap.
// Usage: smoothboot_pauser_stress [--no-lock | --toolhelp] [--module-lookup] [iterations]
//   default         SmoothBoot's pauser with the loader and heap locks held while suspending
//   --no-lock       the same enumeration without the locks
//   --toolhelp      LeviLamina's original GlobalThreadPauser (system-wide Toolhelp snapshot)
//   --module-lookup also look up a module while paused (not observed in the hook path; it waits on
//                   the loader's module table lock, which no pauser can take beforehand)
// Exit code 0 = all iterations completed. A deadlock shows up as a hang, so run it with a timeout.
#include "mod/FastPauser.hpp"

#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <tlhelp32.h>

namespace {
// Copy of ll::thread::GlobalThreadPauser's constructor (LeviLamina 26.60.14).
void toolhelpSuspend(std::vector<std::thread::id>& ids) {
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    auto const pid = GetCurrentProcessId(), tid = GetCurrentThreadId();
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(h, &te)) {
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != tid) {
                if (HANDLE t = OpenThread(THREAD_SUSPEND_RESUME, false, te.th32ThreadID)) {
                    if (static_cast<int>(SuspendThread(t)) != -1) ids.push_back(std::bit_cast<std::thread::id>(te.th32ThreadID));
                    CloseHandle(t);
                }
            }
            te.dwSize = sizeof(te);
        } while (Thread32Next(h, &te));
    }
    CloseHandle(h);
}

DWORD WINAPI shortThread(LPVOID) {
    HANDLE heap = GetProcessHeap();
    HeapFree(heap, 0, HeapAlloc(heap, 0, 128));
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    bool lock = true, toolhelp = false, moduleLookup = false;
    int  iters = 3000;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--no-lock") lock = false;
        else if (a == "--toolhelp") toolhelp = true;
        else if (a == "--module-lookup") moduleLookup = true;
        else iters = std::atoi(argv[i]);
    }
    if (!sb::fast::init()) {
        std::puts("NtGetNextThread unavailable");
        return 2;
    }
    std::printf(
        "mode=%s module-lookup=%d iterations=%d\n",
        toolhelp ? "toolhelp" : (lock ? "lock" : "no-lock"),
        moduleLookup ? 1 : 0,
        iters
    );
    std::fflush(stdout);

    std::atomic<bool>        stop{false};
    std::vector<std::thread> workers;
    for (int i = 0; i < 6; ++i) {
        workers.emplace_back([&] {
            HANDLE heap = GetProcessHeap();
            unsigned seed = 1;
            while (!stop.load(std::memory_order_relaxed)) {
                seed = seed * 1103515245u + 12345u;
                HeapFree(heap, 0, HeapAlloc(heap, 0, 64 + (seed >> 16) % 4096));
            }
        });
    }
    // New threads allocate their TLS from the process heap during loader initialisation.
    workers.emplace_back([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            if (HANDLE t = CreateThread(nullptr, 0, shortThread, nullptr, 0, nullptr)) {
                WaitForSingleObject(t, INFINITE);
                CloseHandle(t);
            }
        }
    });
    // Module loads hold the loader lock.
    workers.emplace_back([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            if (HMODULE m = LoadLibraryW(L"version.dll")) FreeLibrary(m);
        }
    });

    std::vector<std::thread::id> ids;
    ids.reserve(4096);
    HANDLE const heap = GetProcessHeap();
    for (int i = 0; i < iters; ++i) {
        ids.clear();
        if (toolhelp) {
            toolhelpSuspend(ids);
        } else if (!sb::fast::suspendOtherThreads(ids, lock)) {
            std::puts("suspendOtherThreads failed");
            return 3;
        }
        // What the hook engine does while the threads are suspended.
        HeapLock(heap);
        HeapUnlock(heap);
        HeapFree(heap, 0, HeapAlloc(heap, 0, 256));
        if (moduleLookup) {
            HMODULE k32 = nullptr;
            if (GetModuleHandleExW(0, L"kernel32.dll", &k32)) FreeLibrary(k32);
        }

        // Same as GlobalThreadPauser's destructor.
        for (auto id : ids) {
            if (HANDLE t = OpenThread(THREAD_SUSPEND_RESUME, FALSE, std::bit_cast<DWORD>(id))) {
                ResumeThread(t);
                CloseHandle(t);
            }
        }
        if (i % 500 == 0) {
            std::printf("iteration %d (%zu threads paused)\n", i, ids.size());
            std::fflush(stdout);
        }
    }
    stop = true;
    for (auto& t : workers) t.join();
    std::puts("PASS");
    return 0;
}
