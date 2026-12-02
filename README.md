# TWD-Final

*The Walking Dead: The Final Season (PC), rebuilt as readable code that runs natively on Android.*

**[Progress](https://deadman30.github.io/TWD-Final/progress.html)** ·
**[Status](STATUS.md)** ·
**[Overview](docs/OVERVIEW.md)** ·
[Discussions](https://github.com/DeadMan30/TWD-Final/discussions) ·
[Contributing](CONTRIBUTING.md)

## What this is

TWD-Final rebuilds *The Walking Dead: The Final Season* (`WalkingDead4.exe`, PC x86-64) so the
game runs natively on Android, prioritizing the critical boot, rendering, input, audio, and game
loop paths needed to reach playable gameplay. Third-party middleware (`openssl`, `bullet`, `curl`,
`jsoncpp`, `zlib`, `enlighten`, `breakpad`, MSVC `crt`, and internal Lua runtime internals)
is excluded from the decompilation denominator and swapped with native/upstream libraries or shims
in [runtime/](runtime/) rather than manually decompiled.

## Status

**Full episode gameplay on Android is still in progress, while the native Android runtime boots, renders, and plays audio on device.** Runtime PE import coverage is **`556 / 556` (`100.00%`: `138` bundled + `418` runtime, milestone `5 of 5: Audio & GameLoop`, `reached_loop`)** via the Vulkan/GLES3 D3D11 shim, AAudio + pure-C Vorbis `FSB5` audio decoder, font/text rasterizer, input, and `TTARCH2` filesystem layers in [runtime/](runtime/); see [BOOT_TRACE.md](docs/BOOT_TRACE.md) for the main-menu critical path and [STATUS.md](STATUS.md) for live decompilation numbers (with middleware/CRT excluded from the decompilation denominator).

[![functions verified](https://deadman30.github.io/TWD-Final/badge-verified.svg)](STATUS.md)
[![functions replaced](https://deadman30.github.io/TWD-Final/badge-replaced.svg)](STATUS.md)
[![code replaced](https://deadman30.github.io/TWD-Final/badge-code.svg)](STATUS.md)
[![replaced in 7 days](https://deadman30.github.io/TWD-Final/badge-week.svg)](STATUS.md)

[<img alt="Progress map of the game's code: green where a function is rewritten and verified, amber where replaced, grey where not yet started" src="https://deadman30.github.io/TWD-Final/progress.svg" width="100%">](https://deadman30.github.io/TWD-Final/progress.html)

**Details:** [full numbers](STATUS.md) · [live progress page](https://deadman30.github.io/TWD-Final/progress.html) · [how it works and layout](docs/OVERVIEW.md)

## Try it

Building targets both **Android `arm64-v8a`** (Android NDK / CMake, OpenGL ES 3.0, AAudio via `android/` and `.tools/android/build_apk.ps1`) and a **Windows/PC host harness** (`twd_boot` / `test_runtime` via CMake), using archives from your own legal PC copy in `game/` (which is git-ignored). See [docs/OVERVIEW.md](docs/OVERVIEW.md) for the architecture and repository layout.

## Help out

Everyone is welcome: map subsystems in Ghidra, rewrite and verify functions, or work on the native
Android runtime and platform abstraction layer. Read [CONTRIBUTING.md](CONTRIBUTING.md) before
opening a pull request.

## Legal

- **No game files.** This repository holds only newly written code, tools, symbol tables, and
  documentation; pre-commit hooks and CI checks refuse game binaries, archives, and extracted assets.
- **Your own copy.** You need your own legally obtained PC copy of *The Walking Dead: The Final
  Season* (`WalkingDead4.exe` and its `Archives/`). We never provide or link to game files.
- **Not affiliated** with, endorsed by, or sponsored by Skybound Games, Telltale Games, or AdHoc
  Studio. *The Walking Dead* and related names are trademarks of their respective owners.

Full text: [docs/LEGAL.md](docs/LEGAL.md).

## License

GPL-2.0 ([LICENSE](LICENSE)). None of this code grants any rights in the game or its assets.
