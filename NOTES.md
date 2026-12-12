# SmoothBoot work notes

## Decisions (2026-12-12)
- Theme: make startup faster when many mods are installed, **without editing other mods**. The user chose this.
- The main target is LeviLamina's mod-enable phase. Vanilla load functions are mostly `MCNAPI` (no symbol), so they cannot be hooked; vanilla init is about 4.4 s.
- `fastThreadPauser` is off by default because it changes loader behaviour for every mod. Measurement is on.
- No icon yet. Do not reuse another mod's icon.
- Not in v0.1: CPU priority control at startup, and the duplicate global pack `setStack` at startup. The latter comes from JavaUI and would mean changing another mod.

## Evidence
- Main instance `latest.log` (2026-12-11 21:16): LeviLamina start at 29.33, mod load finished at 29.61, enable started at 34.03, `34 個のMODを有効化しました (10.3秒)`, Title at 45.42. Earlier runs: 8.4–11.0 s for enabling.
- JavaUI-only instance: enabling takes 1.6 s for 1 mod.
- LeviLamina v26.60.14 source (`Research/LeviLamina-26.60.14`):
  - `Hook.cpp`: `shouldHookSuspendThreads() = status != Default`.
  - `main_win.cpp`: `enableAllMods()` runs inside the `_InitComplete` hook while the status is `Starting`.
  - `GlobalThreadPauser_win.cpp` takes a `CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD)` on every pause.
- On this PC: 7306 threads system-wide; one snapshot plus walk takes about 45 ms (Python ctypes).
- Exports in LeviLamina.dll 26.60.14:
  - `??0GlobalThreadPauser@thread@ll@@QEAA@XZ`
  - `??1GlobalThreadPauser@thread@ll@@QEAA@XZ`
  - `?onEnable@Mod@mod@ll@@IEAA?AV?$expected@...`

## Verification log
- 2026-12-12: DLL build OK with 0 warnings. Core tests pass (`smoothboot_tests`).
- 2026-12-12: deployed to `マイ1.26.60.05インスタンス\mods\SmoothBoot`. SHA-256 1627761C…D716B matches.
- Pending: in-game launch with fastThreadPauser=false (baseline), then with true (comparison).
