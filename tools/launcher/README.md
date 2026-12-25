# Launcher release (Linux x86_64)

A release for [Recomp Launcher](https://recomplauncher.com) that builds the game on the player's machine. It holds the
patched rexglue-sdk (prebuilt), its codegen tool, our hooks, and a portable clang/lld/ninja with a sysroot. It holds
**nothing from the game**: no disc files, no translated code, no game executable. `check_release.sh` enforces that.

| File | What it does |
|---|---|
| `toolchain.Dockerfile` | clang, lld and ninja from source at pinned commits, on Ubuntu 24.04 (glibc 2.39) |
| `build_release.sh` | builds the SDK and assembles `work/launcher/release`; `--archive` also makes the `.tar.xz` and the SDK source archive that must be published with it |
| `collect_licenses.sh` | the notices of everything in the release, and `SOURCES.txt` |
| `check_release.sh` | fails if a release folder has game files, XEX files or translated functions |
| `prepare.sh` | setup step on the player's machine: check disc, extract, translate, compile, link |
| `eden_prep.cpp` | small helper: reads disc images and sorts `.eh_frame_hdr`, so the player needs no Python |
| `start.sh` | starts the finished game (`play.sh` in the data folder) |
| `recomplauncher.json` | launcher manifest |

Build it:

```bash
tools/build/setup_sdk.sh
docker build -t eden-recomp:launcher-toolchain -f tools/launcher/toolchain.Dockerfile tools/launcher
EDEN_GAME=work/game tools/launcher/build_release.sh --archive   # EDEN_GAME: also compare against your disc's files
```

The player needs glibc 2.39 or newer and the X11 and Wayland client libraries, which any desktop has. Without the launcher: `./prepare.sh --game=<disc.iso>` and then `./start.sh`.

`prepare.sh` can be interrupted and run again: the extracted disc, the translated code and every compiled object are
kept. `ready` in the data folder is written last. It refuses a data folder whose `bin`, `build` or `assets` it did not
create.
