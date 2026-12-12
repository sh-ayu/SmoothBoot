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
- 2026-12-12 19:15 in-game, fastThreadPauser=false, 35 mods:
  - Loaded; all 3 hooks OK; per-mod timing works.
  - Enabling took 11.28 s. 193 thread pauses took 11.49 s (about 59 ms each, 80 threads on average).
- 2026-12-12 19:19 in-game, fastThreadPauser=true, 36 mods (ChatTranslator started loading between the runs; not related to SmoothBoot):
  - Enabling took **0.91 s** (LeviLamina log: `36 個のMODを有効化しました (0.9秒)`).
  - The same 193 pauses took 0.79 s.
  - Every mod logged its usual enabled line (CameraOverhaul hooks all ok).
  - The D3D12 overlays (ImpactPulse, simpRec) initialised.
  - Shutdown was normal.
- `[Strontium] Some hooks could not be removed` at shutdown appears in every log since 2026-12-11, before SmoothBoot existed, so it is pre-existing.
- Not settled:
  - Process creation → SmoothBoot load takes about 11.4 s, both runs. This happens before LeviLamina loads mods, possibly in the launcher, GDK or PreLoader. Not investigated.
  - Game init varied 11.85 s → 5.49 s between the runs (probably cold cache), so total boot is a noisy metric. Compare mod-enable time instead.
- 2026-12-12: baseline comparison now falls back to a run with a different mod count. Tests pass and the build has 0 warnings.
  - Deployed SHA-256 27DED3C9…77153.
  - The previous DLL is in `mod-backups/SmoothBoot-0.1.0-01a9bfa`.
  - The deployed config has fastThreadPauser=true; the shipped default stays false.

## Startup probe and the main-instance loader failure (2026-12-12 19:28 to 20:25)
- 19:28: deployed a build with a startup probe (`StartupProbe.cpp`, not committed yet; SHA-256 4B10E03A…). It records the LoadTime of each module, thread creation times and CPU time at `load()`.
  - The `LDR_DATA_TABLE_ENTRY` LoadTime offset 0x100 was checked on this Windows build with a Python process.
- From 19:42 every launch of `マイ1.26.60.05インスタンス` failed before any mod loaded. LeviLamina logged about 800 `FTL Couldn't find: <symbol>`, ending with `MemoryTrackerAnon::memoryAllocator`.
  - The game kept running vanilla.
  - There was no banner and no log rotation.
- The failure stayed in every one of these cases, so none of them is the cause:
  - the last good SmoothBoot build (e065292)
  - SmoothBoot removed
  - only LeviLamina left in `mods`
  - `logs` and `mod-backups` moved out
  - `Minecraft Bedrock` (game data) renamed
  - the root `PearlTrajectory.backup-*.dll` files, `mods_disabled` and the fresh data folder moved out
- `JavaUI単体1.26.60.05` launched fine at 19:59. Compared with the main instance:
  - Minecraft.Windows.exe, PreLoader.dll, bedrock_runtime_data, LeviLamina.dll, LeviLauncher.dll and PreLoaderConfig.json are identical (SHA-256).
  - Instance settings and all top-level files are the same.
- Things checked that showed nothing:
  - The running process used the instance's own exe, PreLoader and LeviLamina.
  - No AppCompat layer or FTH entry for the exe.
  - No Store, GamingServices or Windows update between 19:24 and 19:42.
  - No cache file written outside the instance during a failing launch.
- LeviLauncher had been updated to 1.2.0-beta.7 at 19:14. The runs at 19:15, 19:19 and 19:24 were fine with it.
  - Its native loader (`LeviLauncher.dll`) defers mod loading to PreLoader when `preloader.dll` exists.
  - It patches the exe's IAT for folder redirects.
  - It logs only through OutputDebugString.
- PreLoader is proprietary and its EULA forbids reverse engineering and AI analysis, so its binary was not analysed.
- Everything was restored to its place.
  - Left in `%LOCALAPPDATA%\LeviLauncher\_parked-main-20261212`: `logs-during-isolation` (logs of the failing runs) and `Minecraft Bedrock.fresh-20261212` (an empty data folder the game created).
- Root cause: unknown. The 11.4 s pre-load investigation is blocked on the main instance until it is fixed.
- 2026-12-12 20:35: the user rebooted Windows. At 20:38 the main instance loaded every mod again: no `Couldn't find`, 36 mods loaded, and SmoothBoot measured normally.
  - No file was changed to fix it, so the cause was some in-memory system state. It is still unknown.
  - Also ruled out before the reboot: LeviLauncher beta.6 (also failed); file attributes, ACLs and locks (same in both instances).
- Lesson: if LeviLamina suddenly logs `Couldn't find` for everything in one instance while the files match a working instance, reboot first before bisecting.

## Pre-load timeline (probe build 4B10E03A, main instance, 2026-12-12 20:41)
- Process age at SmoothBoot load(): 9233 ms. Process CPU: 9063 ms. The first (main) thread used 9047 ms of CPU. Only 6 threads existed.
- Module timeline:
  - exe at +17 ms, PreLoader.dll at +20 ms.
  - All static imports done at +26 ms (v8_zlib.dll).
  - Then **8682 ms with no new module**.
  - LeviLamina.dll at +8708 ms, SmoothBoot.dll at +9231 ms.
- Conclusion: the main thread does single-threaded, CPU-bound work before LeviLamina is loaded. It is not I/O or AV waiting. It is most likely PreLoader initialisation.
  - PreLoader is proprietary and was not analysed, so this is an outside timing measurement only.
- A mod cannot reach this phase, so SmoothBoot cannot shorten it.
- Same run: game init 3.98 s, mod enabling 0.82 s (fastThreadPauser on), total 14.04 s.

## Loading-screen hang with fastThreadPauser (2026-12-12 21:00)
- What happened: the main instance hung at 97% (probe build 4B10E03A, fastThreadPauser on). 80 of 81 threads were suspended, and the process did not respond.
- Evidence (full dump, analysed with WinDbgX `~* kc`, `!locks`):
  - Main thread: `_InitComplete` → `enableAllMods` → Footfall enable → `ll::memory::hookEx` → `PreLoader!pl_hook_ex` → `HeapLock` → waiting on the process heap critical section.
  - Owner of that lock: thread 0x3bf0, a new thread inside `LdrpInitializeThread` → `LdrpAllocateTls` → `RtlAllocateHeap` (extending the heap). The pauser had suspended it while it held the lock.
- Fix (FastPauser.cpp): take `LdrLockLoaderLock` and `HeapLock` on every heap from `GetProcessHeaps` before enumerating and suspending threads, then release them. A thread that wants those locks is then waiting for us, never holding them.
- Stress test `smoothboot_pauser_stress` (built with `--with_mod=n`):
  - Setup: 6 heap-churn threads, a thread-spawner and a LoadLibrary loop. Each iteration suspends, then does HeapLock and HeapAlloc, then resumes.
  - `--toolhelp` (LeviLamina's original pauser): hangs at iteration 0, 3 of 3 runs.
  - `--no-lock`: hangs at iteration 0, 3 of 3 runs.
  - Default (locked): 20,000 iterations in about 1.2 s, 3 of 3 runs. 500,000 iterations in 25.8 s.
- Remaining risk: `--module-lookup` (GetModuleHandleEx while paused) hangs with every pauser. It waits on the loader's module table SRW lock, which cannot be taken from outside.
  - The original pauser has the same risk.
  - The hook path did not show it. Only the heap lock was observed.
- Deployed fixed v1.0.0 (DLL 2CD7EED0…). The deployed config was set back to fastThreadPauser=true for verification.

## v1.0.0 release (2026-12-12)
- Verification after the heap/loader-lock fix:
  - 5 launches of the main instance (21:29–21:32) with fastThreadPauser on. All finished.
  - Mod enabling took 0.70–0.83 s, except 2.47 s on the first launch. 193 pauses in each run.
  - The user saw no problem in repeated launches.
- Icon: the user picked D2 (loading bar in the game's style with speed lines). It is generated by `scripts/make_icon.py`.
- Published:
  - https://github.com/sh-ayu/SmoothBoot (public, topics as for the other mods)
  - Tag v1.0.0, release `SmoothBoot v1.0.0 (LeviLamina Client 26.60)`
  - Asset `SmoothBoot-client-windows-x64.zip`, SHA-256 96e6b8c3…; it contains DLL 2cd7eed0…, the build that was tested.
- Checked: the downloaded asset matches the local zip, the zip contents and manifest version are 1.0.0, and the raw icon URL returns 200.
- The shipped default is fastThreadPauser=false. The main instance has it set to true.
- PreLoader issue: https://github.com/LiteLDev/PreLoader/issues/13 (the ~9 s CPU phase before LeviLamina loads).
- Still to do: check that the LeviMC Discover crawl lists the mod. Order: release → Discover → existing PR → catalog.
