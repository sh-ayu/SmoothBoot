# Changelog

## [1.0.1] - 2026-12-14

### Fixed

- Fix `lip install`: depend on `github.com/LiteLDev/LeviLamina` with a version range instead of the removed `#client` variant / an exact version. No code changes; the DLL is the same as in v1.0.0.

## 1.0.0 - 2026-12-12

First release.

- Records boot timings to the log and to `data/`:
  - each startup phase: before mods, game init, and mod enabling
  - each mod's enable time and the thread pauses it causes
  - module load times before any mod runs
- `fastThreadPauser` (off by default) lets LeviLamina enable mods much faster at startup.
  - It finds the threads to pause by looking only at this process, instead of taking a system-wide thread snapshot for every hook.
  - Measured with 35–36 mods: mod enabling went from 11.28 s to 0.82 s.
  - While suspending, it holds the loader lock and every heap lock.
    - Without this, a thread could be suspended while holding the heap lock (for example a new thread allocating its TLS), and the hook engine then waited for that lock forever.
    - A pre-release build hung at the loading screen this way.
    - LeviLamina's own pauser can hit the same deadlock.
    - Stress test (`tests/PauserStress.cpp`): the original pauser and an unlocked pauser deadlock on the first iteration. The locked pauser completes 500,000 iterations.
