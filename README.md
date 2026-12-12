# SmoothBoot

LeviLamina client mod for Minecraft Bedrock (26.60.x). It measures how long startup takes and, when enabled, shortens the part of startup where LeviLamina enables mods. That part grows with every installed mod.

## Why mod enabling is slow

All mods are enabled inside `MinecraftGame::_InitComplete`. At that point LeviLamina is in the `Starting` state, so every hook a mod installs creates an `ll::thread::GlobalThreadPauser`. The pauser suspends every other thread of the game, and to find them it takes a **system-wide** Toolhelp snapshot (`CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD)`). On a desktop with about 7,000 threads, one snapshot takes about 45 ms. With 34 mods there are a few hundred of these pauses, which add up to about 10 seconds.

## What SmoothBoot does

- **Measurement** (on by default): records the time from process start to the end of `_InitComplete`, the vanilla init phase, how long each mod's `enable()` takes, and how many thread pauses each mod causes and how long they take. The results go to the log, `data/boot_history.csv` and `data/boot_last_mods.csv`. Each run is compared with the previous run and with the last run that used the other `fastThreadPauser` setting.
- **`fastThreadPauser`** (off by default): only while mods are being enabled at startup, it replaces the pauser's constructor with an enumeration of this process's threads (`NtGetNextThread`). The pauser still suspends the same threads and still resumes them through LeviLamina's own destructor; only the lookup is cheaper. Other mods are not modified.

Safety limits:
- The fast path is active only inside the first `_InitComplete`. Hooks installed later use LeviLamina's original code.
- It is used only on LeviLamina 26.60.x, whose `GlobalThreadPauser` layout was checked. On any other version, or when `NtGetNextThread` is missing, SmoothBoot falls back to the original and logs why.
- If the enumeration cannot start, that pause falls back to the original constructor.

## Config (`config/config.json`)

| Key | Default | Meaning |
|---|---|---|
| `fastThreadPauser` | `false` | Use the faster thread pause while mods are enabled at startup |
| `measure` | `true` | Record timings and write the CSV files |
| `historyLimit` | `200` | Rows kept in `boot_history.csv` |
| `logSlowestMods` | `5` | How many of the slowest mod enables to log |

Recovery: set `fastThreadPauser` to `false`, or remove `mods/SmoothBoot`.

## Build

```
xmake f -m release -y
xmake build SmoothBoot
xmake f -m release --with_mod=n -o build-tests -y && xmake build smoothboot_tests && xmake run smoothboot_tests
```
