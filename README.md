# SmoothBoot for LeviLamina

[日本語版 README はこちら (README.ja.md)](README.ja.md)

SmoothBoot is a client mod for **Minecraft: Bedrock Edition** on **LeviLamina Client 26.60.x**. It measures where startup time goes, and it makes LeviLamina enable a large number of mods much faster. It does not change any other mod.

---

## Compatibility

- **Minecraft: Bedrock Edition**: `1.26.60.5` (Windows x64)
- **LeviLamina Client**: `26.60.x` (built against the `26.60.14` client SDK, tested on `26.60.14`)
- **ModMenuBE**: settings screen in English and Japanese through the bundled `modmenu.json`. Changes apply on the next launch.
- **Multiplayer**: fully client-side.

---

## Measured results

Measured on an Intel Core i5-12400F with Windows 11 and 35–36 LeviLamina mods.

| Phase | `fastThreadPauser` off | `fastThreadPauser` **on** |
| --- | ---: | ---: |
| Enabling all mods | `11.28 s` | **`0.82 s`** (-93%) |
| Thread pauses while enabling (193) | `11.49 s` | `0.67 s` |
| Process start → end of `_InitComplete` | `34.5 s` | `14.0 s` |

The total includes game init, whose time varies a lot with disk cache. Compare runs by the time spent enabling mods.

---

## Why enabling many mods is slow

LeviLamina enables all mods inside `MinecraftGame::_InitComplete`. While it does that, every hook a mod installs pauses all other threads of the game. LeviLamina finds those threads with a **system-wide** Toolhelp snapshot, which lists every thread of every process on the PC. On a desktop with about 7,000 threads, one snapshot takes about 45 ms. With 30+ mods there are a few hundred pauses, and they add up to about 10 seconds.

## What SmoothBoot does

### Measurement (on by default)

- Hooks `_InitComplete`, each mod's enable, and the thread pauser. It records:
  - process start → SmoothBoot load
  - game init
  - mod enabling
  - per-mod enable time and the number and time of the thread pauses each mod causes
- When SmoothBoot loads, it also reads the module load times that Windows records. This shows what happened before any mod could run.
- It writes a summary to the log and compares the run with the previous run and with the last run that used the other `fastThreadPauser` setting.
- Files in `mods/SmoothBoot/data/`:

| File | Content |
| --- | --- |
| `boot_history.csv` | one row per startup |
| `boot_last_mods.csv` | per-mod enable times of the last startup |
| `boot_modules.csv` | module load times before mods loaded |
| `boot_threads.csv` | thread creation and CPU times before mods loaded |

### `fastThreadPauser` (off by default)

- While mods are enabled at startup, SmoothBoot replaces the pauser's thread lookup. Instead of a system-wide snapshot, it lists only this process's threads (`NtGetNextThread`).
- The same threads are suspended, and LeviLamina's own code resumes them. Only the lookup is cheaper.
- While it suspends threads, it holds the loader lock and the lock of every heap. No thread can then be stopped while holding one of those locks, which would hang the hook that follows.
  - LeviLamina's original pauser does not take these locks.
  - In the stress test in `tests/PauserStress.cpp`, the original pauser deadlocks on the first iteration, and SmoothBoot's pauser completes 500,000 iterations.
- It is used only inside the first `_InitComplete`. Mods enabled later use LeviLamina's original code.
- It is used only on LeviLamina `26.60.x`, whose pauser layout was checked. On any other version, or when the lookup cannot start, SmoothBoot falls back to the original and logs why.

To turn it on, set `"fastThreadPauser": true` in `mods/SmoothBoot/config/config.json`, or use the ModMenuBE screen, and restart the game.

---

## Config (`mods/SmoothBoot/config/config.json`)

| Key | Default | Meaning |
| --- | --- | --- |
| `fastThreadPauser` | `false` | Speed up the thread pauses made while mods are enabled at startup |
| `measure` | `true` | Record timings and write the CSV files |
| `historyLimit` | `200` | Rows kept in `boot_history.csv` |
| `logSlowestMods` | `5` | How many of the slowest mod enables to log |

Older config files load fine. Missing keys take their defaults.

**Recovery:** set `fastThreadPauser` to `false`, or remove `mods/SmoothBoot`.

---

## Limits

- Before LeviLamina loads, the loader spends several seconds of CPU on the main thread. On the test PC it was about 8.7 s.
  - No mod runs at that point, so SmoothBoot can only measure it.
  - Use `boot_modules.csv` and `boot_threads.csv` to see this phase.
- Vanilla game init (about 4 s) is not changed.

---

## Build

```
xmake f -m release -y
xmake build SmoothBoot
xmake f -m release --with_mod=n -o build-tests -y && xmake build smoothboot_tests && xmake run smoothboot_tests
```

## License

MIT
