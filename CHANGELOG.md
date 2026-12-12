# Changelog

## 1.0.0 - 2026-12-12

First release.

- Records boot timings to the log and to `data/`:
  - each startup phase: before mods, game init, and mod enabling
  - each mod's enable time and the thread pauses it causes
  - module load times before any mod runs
- `fastThreadPauser` (off by default) lets LeviLamina enable mods much faster at startup.
  - It finds the threads to pause by looking only at this process, instead of taking a system-wide thread snapshot for every hook.
  - Measured with 35–36 mods: mod enabling went from 11.28 s to 0.82 s.
