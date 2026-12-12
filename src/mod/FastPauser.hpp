#pragma once

#include <thread>
#include <vector>

namespace sb::fast {

// Resolves ntdll!NtGetNextThread. Returns false when it is unavailable.
bool init();
bool available();

// Suspends every thread of this process except the calling one and appends their ids to `ids`,
// the same contract as ll::thread::GlobalThreadPauser's constructor, but it enumerates only this
// process instead of taking a system-wide Toolhelp snapshot.
// Returns false (with nothing suspended) when the enumeration could not start; the caller then
// falls back to LeviLamina's original implementation.
bool suspendOtherThreads(std::vector<std::thread::id>& ids);

} // namespace sb::fast
