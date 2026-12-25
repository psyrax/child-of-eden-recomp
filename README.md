# Child of Eden — static recompilation for Linux, Windows and Xbox Series X|S

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/3034-child-of-eden/)

![Status: playable, work in progress](https://img.shields.io/badge/status-playable%20%C2%B7%20work%20in%20progress-yellow)

> **Status: playable, work in progress.** The game boots and can be played from start to finish with a controller,
> and the first two archives (Matrix and Evolution) have been completed by a person on a ROG Ally. It is not finished:
> four archives still lack a human playthrough, some problems only show up when a person plays, and parts of the
> runtime are still being tuned (see [TODO](#todo)). If you build this with your own copy of the game and find a bug,
> please [open an issue](../../issues) with the archive, what you saw, your GPU/driver and the `logs/` file of that
> session, or send a pull request. Do not attach game files, recompiled binaries or long gameplay captures.

An unofficial static recompilation of **Child of Eden** (Xbox 360, 2011) into a native x86_64 executable
for **Linux**, **Windows** and **Xbox Series X|S** (Developer Mode); see [Platforms](#platforms).
The game's PowerPC code is translated to C++ with [rexglue-sdk](https://github.com/rexglue/rexglue-sdk) and built
against its Xenia-derived runtime, which renders with Vulkan. No emulator runs at play time.

**This repository contains no game code and no game data.** It holds only what we wrote: build scripts, patches to
the open-source runtime, a hook file, a launcher, test tooling and documentation. To build anything playable you
need **your own legally obtained copy of the game** (an Xbox 360 disc image). Nothing here downloads the game, and
the output of the build — the recompiled executable and the package around it — contains game code and data and
**must not be redistributed**. For the same reason, no release contains a playable game: the Linux package for
[Recomp Launcher](tools/launcher/README.md) holds only the runtime and the tools, and builds the game on your machine
from your disc image.

This project is not affiliated with or endorsed by Q Entertainment, Ubisoft or Microsoft.

## Platforms

| Platform | State | How it is built | Notes |
|---|---|---|---|
| **Linux** x86_64 (PC, ROG Ally) | Playable; the main target | Container build in this repo ([Build](#build)) | Most play time; Matrix and Evolution completed by a person on a ROG Ally |
| **Windows** x86_64 | Runs (Vulkan or D3D12) | Same code and patch series; Windows build scripts not published yet | Tested on one PC with an NVIDIA GPU; less play time than Linux |
| **Xbox Series X\|S** (Developer Mode) | Plays on a Series X | Sideloaded UWP package: `patches/xbox-uwp/`, `tools/xbox/` | 1280x720; Series S not tested yet; see [docs/xbox.md](docs/xbox.md) |

## Status

Measured on the development machines (an x86_64 Linux PC with a Radeon RX 9070 XT, and a ROG Ally running CachyOS):

- Boots, renders, plays audio, saves, and is playable with a controller at 60 fps (1280x720 internal; `--scale=2`
  renders at 2560x1440).
- All six archives (Matrix, Evolution, Beauty, Passion, Journey, Hope) have been completed on the build machine by
  the test bot **with debug cheats** (invincibility and auto-aim).
- **Matrix and Evolution have been completed by a person** on a ROG Ally (2026-12-03). The other four archives have
  not been played end to end by a person yet.
- **Windows: runs on the developer's Windows PC** (NVIDIA GPU), with Vulkan or D3D12. It is built from the same
  recompiled code and the same patch series (0009-0011 and the D3D12 part of HDR only touch the D3D12 backend).
  Verified there: boot, and Evolution with the memexport readback on at 60 fps without a crash (Vulkan, 2026-11-26).
  Limits: the Windows build scripts and the launcher are **not in this repository yet** (the build instructions below
  are Linux only), there is no Windows package, and it has had far less play time than the Linux build.
- Playtested on a ROG Ally. A fix for 30 fps drops on battery was verified there. Known issue: on battery the frame
  rate drops when the final boss of Evolution fills the screen; it is mostly a GPU limit (see `docs/DEVLOG.md`,
  2026-12-03). Patch 0008 cut the biggest cost there (from 53–54 to about 58 fps on an integrated Radeon 740M, 60 fps on
  the Ally on AC power); the test on battery is still pending.
- Controller mode only. Kinect is not supported in the playable package (Kinect imports are stubs).
- In-game settings menu (hold START for about a second) in English, Spanish, French, German, Italian, Portuguese
  and Japanese; the translations have not been reviewed by native speakers.
- Gyro aiming is implemented but was only tested with a virtual controller.
- **Xbox Series X|S in Developer Mode: plays on a Series X** (2026-12-08), as a sideloaded UWP package built from
  the same code plus the patches in `patches/xbox-uwp/`. 1280x720, shaders compiled behind a progress screen at each
  start; HDR on the console is in progress. See [docs/xbox.md](docs/xbox.md).
- **VR is an experiment** (`docs/analysis/vr-*.md`): OpenXR output and streaming to a Meta Quest 2 through WiVRn
  were exercised only against Monado's simulated headset, never on a physical headset.

Only the "USA, Europe" disc release was used (hashes in [docs/FEASIBILITY.md](docs/FEASIBILITY.md)). Other
releases are untested and the function addresses in `game/` may not match them.

Known problems and design decisions are in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## TODO

The full list, with the reason for each item, is in the [wiki](../../wiki/TODO). In short:

- [ ] A person plays Beauty, Passion, Journey and Hope end to end (so far only the bot did, with cheats).
- [ ] Evolution final boss on a ROG Ally **on battery** with patch 0008.
- [ ] The remaining GPU cost of the Evolution final boss (an FP16 post-process pass at 320 px, about 1.8 ms on the
      740M), if battery play still drops frames.
- [ ] Windows: publish the build scripts and the launcher; make a package.
- [ ] HDR output (patches 0013-0016, off by default, `EDEN_HDR=1`): seen on a real HDR monitor on Windows; a launcher
      option and more play time are missing.
- [ ] Gyro aiming on the ROG Ally (InputPlumber exposes the controller without the sensor).
- [ ] Find the cause of the single 26–60 ms stutter around second 169 of Matrix.
- [ ] Review the settings-menu translations with native speakers.
- [ ] VR: test on a physical Meta Quest 2 (only a simulated headset so far).
- [ ] Xbox: switch the TV to HDR from the app (the console reports no SMPTE 2084 mode at 4K 59.94 Hz); try a Series S.
- [ ] Rebase the patch series when rexglue-sdk publishes a newer release.

## Releases

Releases are snapshots of this repository (scripts, patches, hooks and docs). Since v0.3.0 they also have a Linux
package that builds the game on your machine from your own disc image ([tools/launcher](tools/launcher/README.md)).
There are no releases of the built game and there will not be: it contains game code and data.
See [Releases](../../releases).

## How it works

```mermaid
flowchart LR
    iso["Your disc image"] --> extract["tools/extract/xdvdfs_extract.py"]
    extract --> game["work/game: default.xex + data"]
    sdk["rexglue-sdk v0.11.0 (upstream)"] --> patch["tools/build/setup_sdk.sh applies patches/sdk"]
    patch --> tool["tools/build/build_rexglue_tool.sh"]
    game --> codegen["tools/build/codegen.sh (PowerPC to C++)"]
    tool --> codegen
    manifest["game/: manifest + hooks"] --> codegen
    codegen --> build["tools/build/build.sh"]
    patch --> build
    build --> pkg["tools/package/make_package.sh"]
    game --> pkg
    pkg --> play["work/package/child-of-eden/play.sh"]
```

The generated C++ calls the SDK's implementations of the Xbox 360 kernel, XAM, audio and input. The game talks to
the GPU through its command ring buffer and the SDK emulates the Xenos command processor on Vulkan, translating
shaders at run time.

## Getting your disc image

The build needs the files from **your own** copy of the game. Nothing here downloads them, and this project will
not help you get them from anyone else.

- **A regular PC drive cannot read it.** DVD and Blu-ray drives with stock firmware see only a small video
  partition on an Xbox 360 disc. The game partition stays hidden, so a failed read is expected and not a fault
  in your drive.
- **Recommended: dump the disc with an Xbox 360 that runs homebrew.** Dump it either as a disc image (ISO) or as a
  plain copy of the disc's files to USB or over the network, then move the result to your PC.
- **Alternative: a PC DVD drive with Kreon firmware.** Only a few older models can run it, and they are hard to
  find today. The Redump project's dumping guides list the supported drives.

What the build expects in `work/game` is the disc's file tree: `default.xex` at the top, plus every other file and
folder with names and letter case unchanged. You can get there two ways:

- **From an ISO:** run `tools/extract/xdvdfs_extract.py`, as in [Build](#build). It copies every file and folder
  of the disc's file system as is, without filtering, converting or renaming anything.
- **From a file-level copy:** a copy made on the console gives the same tree, so put it in `work/game` directly
  and skip the extractor. Only the ISO route has been tested, so please open an issue if a file copy behaves
  differently.

A "Games on Demand" container, which some console tools produce, is not a file tree and will not work as is.

To check your dump, compare it with the hashes in [docs/FEASIBILITY.md](docs/FEASIBILITY.md): the ISO, and
`default.xex` on its own, which also works for a file-level copy. Only the "USA, Europe" release has been tested.
Other releases may build, but the function addresses in `game/` may not match them.

## Build

Requirements: Linux x86_64, Docker (or Podman with `ENGINE=podman`, untested), about 8 GB of free RAM, roughly
10 GB of disk, git and python3. Everything is compiled inside containers; nothing is installed on the host.
All generated files go to `work/` (git-ignored; set `EDEN_WORK` to put them elsewhere).

```bash
containers/build_images.sh                                         # build and test images (Ubuntu 26.04, clang 21)
python3 -I tools/extract/xdvdfs_extract.py /path/to/game.iso work/game   # your own disc image
tools/build/setup_sdk.sh                                           # fetch rexglue-sdk v0.11.0, apply patches/sdk
tools/build/build_rexglue_tool.sh                                  # the codegen tool
mkdir -p work/project && cp -r game/. work/project/                # manifest + hook sources
tools/build/codegen.sh                                             # PowerPC -> C++ (about a minute and a half)
tools/build/build.sh                                               # compile and link (the long step)
tools/package/make_package.sh                                      # assemble work/package/child-of-eden
```

## Play

```bash
work/package/child-of-eden/play.sh            # fullscreen, controller
work/package/child-of-eden/play.sh --windowed --keyboard
```

The package runs on any Linux x86_64 system with Vulkan and a glibc at least as new as the build image's
(2.43 at the time of writing); `play.sh` checks this. Options, controls and the in-game settings menu are described
in [tools/package/README-package.md](tools/package/README-package.md), which is also copied into the package.
To move the package to a handheld, copy the whole directory, or see `tools/handheld/`.

## Test without a display

`tools/test/run.sh <N> <actions...>` starts the game in headless gamescope inside a container, sends timed key
presses, takes screenshots and can drive a bot. It needs a Vulkan GPU on the host. Example, a bot run of the first
level with the debug cheats:

```bash
EDEN_INVINCIBLE=1 EDEN_AUTOAIM=1 BOT_SHOT=5 tools/test/run.sh 1 k33:Return k40:l k46:space f62 b72-600
```

The debug environment variables are listed in [docs/DEBUG-SWITCHES.md](docs/DEBUG-SWITCHES.md).

## Repository layout

| Path | Contents |
|---|---|
| `game/` | Codegen manifest, CMake project and `src/eden_*.cpp` (our hooks, split by topic: bot cheats, D3D wait, VR experiments; readable names of the game functions in `src/eden_names.h`) |
| `patches/sdk/` | Our changes to rexglue-sdk v0.11.0, as a patch series (see [patches/README.md](patches/README.md)) |
| `patches/xbox-uwp/` | The Xbox Series X\|S (Developer Mode) UWP port, on top of `patches/sdk/` |
| `patches/gamescope/` | A gamescope fix needed to record video through PipeWire |
| `tools/extract`, `tools/analysis` | Disc extraction and static-analysis helpers for the executable |
| `tools/build`, `tools/package` | SDK setup, codegen, build, packaging and the `play.sh` launcher |
| `tools/test`, `tools/profile` | Headless test harness, bot actions, profiling and power measurement |
| `tools/handheld` | Updating and testing an install on a handheld over ssh |
| `tools/vr` | Experimental OpenXR / WiVRn scripts |
| `tools/xbox` | Xbox port: Windows build, package, Device Portal deploy and console scripts, and the UWP API audit |
| `containers/` | Dockerfiles for the build, test, capture and VR images |
| `docs/` | Architecture, feasibility study, analyses and the full development log |
| `VERSIONS.md` | Pinned upstream sources |

## Documentation

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — how the pieces fit, design decisions, known problems.
- [docs/FEASIBILITY.md](docs/FEASIBILITY.md) — the original feasibility study (engine, middleware, imports, tool comparison).
- [docs/xbox.md](docs/xbox.md) — the Xbox Series X|S (Developer Mode) port: status, patches, build and deploy.
- [docs/analysis/](docs/analysis/) — dated investigations: exception tables, thread exit, GPU startup, XMA audio, VR stages.
- [docs/DEVLOG.md](docs/DEVLOG.md) — the complete engineering log, including what did not work.
- [Wiki](../../wiki) — project history iteration by iteration, and the TODO list.

## AI disclosure

This project is developed with an AI coding agent (Claude Code) directed by a person: the analysis, the hooks, the
runtime patches, the tools and most of this documentation were written by the agent. What decides whether a change is
right is not the agent's word but measurements on real hardware: a scripted bot has to finish all six archives on the
build machine at 60 fps without a crash, the frame-time and stutter logs are compared before and after each change, and
a person plays the result on a ROG Ally (Matrix and Evolution completed so far). `docs/DEVLOG.md` keeps the record,
including the hypotheses that turned out wrong.

## License and credits

Our own scripts, tools, hooks and documentation are under the MIT license (see [LICENSE](LICENSE)). The files in
`patches/sdk/` are modifications of rexglue-sdk and are offered under its BSD-3-Clause license;
`patches/gamescope/` follows gamescope's license.

Built on [rexglue-sdk](https://github.com/rexglue/rexglue-sdk) and, through it, on
[Xenia](https://github.com/xenia-project/xenia). Early measurements used
[XenonRecomp](https://github.com/hedge-dev/XenonRecomp). VR experiments use Monado and WiVRn.

Child of Eden is © Q Entertainment / Ubisoft. All trademarks belong to their owners.
