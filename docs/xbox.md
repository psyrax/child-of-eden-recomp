# Xbox Series X|S (Developer Mode) port

An experimental port of this recompilation to the UWP app partition, so the game runs on an Xbox Series X|S in
**Developer Mode** (Dev Home, sideloaded package). It is the same recompiled code and the same SDK patch series as
the Linux and Windows builds, plus 15 SDK patches for UWP in [`patches/xbox-uwp/`](../patches/xbox-uwp/) and the
Windows-side scripts in [`tools/xbox/`](../tools/xbox/).

Nothing from the game is in this repository. The package you build carries your own copy of the game data and
the code recompiled from your own executable; it is only meant to be sideloaded on your own console in Developer
Mode. This is not a retail Xbox app and cannot be published as one.

## Status (2026-12-08)

- **Windows 11:** the UWP package runs with D3D12 at 59.9 fps in a level.
- **Xbox Series X in Dev Mode: the game plays.**
  - Renders at 1280x720; the swap chain is 1920x1080.
  - Memory: commit 2.2-2.9 GB; GPU dedicated memory about 430 MB of 512 MB.
  - Shaders: the console compiles its 520 pipelines at every start, about 30 s behind a progress screen. The
    shaders themselves come from a cache filled beforehand by the test bot on the PC, without anyone playing
    (`bot-cache.ps1`).
  - Input: Windows.Gaming.Input. B (the system Back request) no longer suspends the app.
- **HDR on the console: in progress** (patches 0014-0015). The HDR10 swap chain works (`R10G10B10A2`,
  `G2084_NONE_P2020`), but the app does not switch the TV to HDR yet: `HdmiDisplayInformation` reports no SMPTE 2084
  mode at 3840x2160 59.94 Hz, although the TV accepts HDR10 there. Patch 0015 logs every mode the console offers.
- Only tested on a **Series X**. The Series S (less memory for Dev Mode games) has not been tried.
- **Not done yet:** upscaling to 4K with a sharper filter than bilinear; stutter counts measured from the console
  logs.

## Patches

`patches/xbox-uwp/0001-0015` apply on top of rexglue-sdk `v0.11.0` **plus** `patches/sdk/0001-0016`needed). Apply them in order with `git apply` (they are plain diffs with a description, like `patches/sdk/`). They
only add code behind `REXGLUE_UWP` / `_WIN32` UWP paths, except 0010 and 0011, which also change the desktop D3D12
build (see the table).

| Patch | What it does |
|---|---|
| 0001 | `REXGLUE_UWP` build option: drops SDL3, Vulkan, glslang and the recompiler tool, defines `WINAPI_FAMILY_APP`, links only `WindowsApp.lib`; app-partition shims (`CreateFile2`, `GetFileSizeEx`, Fiber `Ex` variants, known folders from `LocalState`); D3D12 presenter on a `CoreWindow` swap chain |
| 0002 | CoreWindow UI driver, XAudio2 audio back end, Windows.Gaming.Input controller back end |
| 0003 | Runs as a packaged app on Windows 11 (D3D12, CoreWindow) |
| 0004 | With no `game_root` setting, use the game folder inside the installed package |
| 0005 | Paints the CoreWindow surface, activates the window |
| 0006 | Windows.Gaming.Input test pad: left stick directions for scripted runs |
| 0007 | Shader preparation progress screen at startup |
| 0008 | Logs suspension, background and the app memory limit to stderr |
| 0009 | Handles the system Back request, so B does not suspend the app |
| 0010 | D3D12: keeps driver-compiled pipelines between runs with `ID3D12PipelineLibrary` (desktop) |
| 0011 | Early errors written to stderr; the UWP entry logs start and exit |
| 0012 | No pipeline library on UWP: on the console it removes the D3D12 device (`0x887A0005`) |
| 0013 | Resolution scale fixed at 1 on UWP and not offered in the menu (scale 2 crashes the console GPU driver) |
| 0014 | HDR on Xbox: asks for an HDR10 display mode; optional HDR10 (PQ) output with `EDEN_HDR_PQ=1` |
| 0015 | Logs every display mode; falls back to the largest HDR10 mode, or else the current one |

Verified on 2026-12-08: 0001-0016 and then the xbox-uwp series apply cleanly to a clean `v0.11.0` checkout, and
the resulting tree matches the SDK working tree the console builds were made from (except trailing whitespace in
one generated shader header, which `git apply --ignore-whitespace` normalizes).

## What you need

- A Windows 11 PC with clang/LLVM, Visual Studio 2022 Build Tools (MSVC with the `store` libraries), the Windows
  SDK 10.0.26100 (C++/WinRT headers, App Certification Kit for `SupportedAPIs-x64.xml`), Ninja and the
  `Microsoft.VCLibs.140.00` framework package. The versions used are in [VERSIONS.md](../VERSIONS.md).
- A desktop Windows build of this project already done in `C:\eden` (its `project\generated` folder: the code
  recompiled from your own executable). **The desktop Windows build scripts are not in this repository yet**, so
  this step is not documented here; the Linux build in the main README produces the same generated sources.
- Your own extracted game data.
- An Xbox Series X|S in Developer Mode with Device Portal enabled.

## Layout on the Windows PC

The scripts use fixed paths under `C:\eden-xbox`:

| Path | What |
|---|---|
| `C:\eden-xbox\src` | A clone of this repository (`apply-base-patches.ps1` reads `src\patches\sdk`) |
| `C:\eden-xbox\rexglue-sdk` | rexglue-sdk, branch `uwp` = v0.11.0 + `patches/sdk` 0001-0016 + `patches/xbox-uwp` |
| `C:\eden-xbox\tools` | The contents of `tools/xbox/win/` and `tools/xbox/package/` |
| `C:\eden-xbox\project`, `build`, `layout`, `out`, `logs` | Generated by the scripts |

## Build, package and deploy

On the Windows PC (PowerShell):

```powershell
# 1. SDK: branch uwp with the base series as one commit, then the UWP series
powershell -ExecutionPolicy Bypass -File C:\eden-xbox\tools\apply-base-patches.ps1
cd C:\eden-xbox\rexglue-sdk
Get-ChildItem C:\eden-xbox\src\patches\xbox-uwp\*.patch | Sort-Object Name |
  ForEach-Object { git apply --ignore-whitespace $_.FullName }
git add -A; git commit -m "UWP series 0001-0015"
cmd /c C:\eden-xbox\tools\uwp-sdk-build.cmd

# 2. Game project (generated code copied from C:\eden) and build
cmd /c C:\eden-xbox\tools\uwp-project.cmd build

# 3. Package layout (-NoRegister: do not register it on this PC, which would wipe its LocalState)
powershell -ExecutionPolicy Bypass -File C:\eden-xbox\tools\uwp-package.ps1 -NoRegister

# 4. Signed MSIX (self-signed CN=EdenXboxLocal certificate) and install on the console
$env:EDEN_XBOX_CONSOLE = '<console IP, shown in Dev Home>'
powershell -ExecutionPolicy Bypass -File C:\eden-xbox\tools\xbox-msix.ps1
powershell -ExecutionPolicy Bypass -File C:\eden-xbox\tools\xbox-deploy.ps1
# In Dev Home on the console, set the app type to Game (see Known issues), then:
powershell -ExecutionPolicy Bypass -File C:\eden-xbox\tools\xbox-config.ps1
powershell -ExecutionPolicy Bypass -File C:\eden-xbox\tools\xbox-app.ps1 start
```

`tools/xbox/sync_sdk.sh` is for developing the SDK on another machine: it copies the files changed in a local SDK
clone to `C:\eden-xbox\rexglue-sdk` over ssh (`EDEN_XBOX_SDK`, `EDEN_XBOX_HOST`, optional `EDEN_XBOX_SSH_OPTS`).

## Scripts (`tools/xbox/`)

**Build** (`win/`):
- `apply-base-patches.ps1`: creates the `uwp` branch with `patches/sdk` 0001-0016 as one baseline commit. Idempotent.
- `uwp-toolchain.cmake`, `uwp-sdk-build.cmd`, `uwp-project.cmd`: clang and Ninja in a `vcvarsall x64 store`
  environment, with `-DREXGLUE_UWP=ON`.
- `uwp-package.ps1`: builds the package layout in `C:\eden-xbox\layout`. Without `-NoRegister` it also registers the
  package on Windows, which **wipes that package's LocalState**.

**Windows runs** (`win/`):
- `run-interactive.ps1`: runs a script in the desktop session (needed when the build PC is driven over ssh).
- `package-debug.ps1`: package debug mode.
- `uwp-measure.ps1`: a measured run of the UWP package; `measure_run.ps1` does the same for the desktop build.
- `bot-cache.ps1`: fills the console's shader cache on the PC with a scripted pad and the bot cheats.

**Console** (`win/`; all take `-Console` or `EDEN_XBOX_CONSOLE`):
- `xbox-msix.ps1`: signed MSIX with a self-signed `CN=EdenXboxLocal` certificate (created on first use, kept in the
  current user's certificate store; nothing secret is in the repository).
- `xbox-deploy.ps1`: installs through the Device Portal REST API.
- `xbox-config.ps1`: uploads `C:\eden-xbox\out\eden.toml` (copy `package/xbox-eden.toml` there first), `env.txt`, the save and the shader cache
  seed to the app's LocalState.
- `xbox-env.ps1 -Env "K=V;K=V"`: writes `env.txt` on the console. Changing it needs a relaunch, not a redeploy.
- `xbox-app.ps1 start|stop|status|logs|shot`: launches and stops the app, reads its state, fetches its logs and
  takes screenshots.

**Package** (`package/`): `AppxManifest.xml` (the version is bumped on each deploy; an update keeps LocalState, a
reinstall does not), plain placeholder tiles, and `xbox-eden.toml`, the console settings.

**Audit**: `uwp_api_audit.py` crosses the static imports of every binary (`llvm-readobj --coff-imports` dumps) with
the UWP supported-API list. The reports are in [analysis/xbox-uwp-audit/](analysis/xbox-uwp-audit/): the desktop
build had 190 imports outside the UWP list (most of them from SDL3); the UWP build has 2 (`OLEAUT32` ordinals 200
and 201; the package installs and runs on the console with them). Static imports only: anything loaded with `LoadLibrary`/`GetProcAddress` was
audited from the source.

## Known issues and decisions

- **Every deploy resets the app type to App in Dev Home.** An App is limited to 1 GB and aborts at boot ("Failed to
  create the 512 MB buffer"). Set it to Game, which allows 5 GB, after each install.
- `ID3D12PipelineLibrary` works on desktop but removes the D3D12 device on the console (`0x887A0005`), so it is
  compiled out on UWP (0012) and the console compiles its pipelines at every start.
- Resolution scale 2 crashes the GPU thread on the console, so the scale is fixed at 1 on UWP (0013).
- The console's driver breaks into the debugger on `UpdateTileMappings`, so `tiled_shared_memory = false` in
  `xbox-eden.toml`.
- scRGB output alone does not switch the console to HDR: the app must request the mode with
  `HdmiDisplayInformation::RequestSetCurrentDisplayModeAsync(..., Eotf2084)` (0014), and that is where it stops today.
- Running logs are locked on the console: stop the app before `xbox-app.ps1 logs`.
- Quoting values through ssh into PowerShell breaks easily; put scripts in files instead of inline commands.
