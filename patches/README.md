# Patches

## `sdk/` — rexglue-sdk v0.11.0

Applied in order by `tools/build/setup_sdk.sh` onto a clean checkout of tag `v0.11.0`
(commit `a3e1d82678ca20d68d4837a8e9ee4652ff073745`). 0001-0005 are split by area and each one also applies on its own;
from 0006 on, several patches build on earlier ones (memexport readback, the D3D12 port, HDR), so apply the series
in order. They have to be rebased when the SDK is updated. The same series is used on Linux and Windows: the D3D12
patches only touch `src/gpu/xenos/d3d12/` and `host/d3d12/`, so the Linux build does not change with them.

| Patch | What it does |
|---|---|
| `0001-hid-gyro-aiming-and-scripted-pad` | Adds the controller's gyro as a velocity summed to the stick (`hid.sdl.gyro*`), and a scripted virtual pad for tests (`EDEN_PAD_SCRIPT`) |
| `0002-ui-controller-settings-menu` | A short settings menu driven by the controller (hold START), with autosave to the config file and seven languages |
| `0003-xma-audio-fixes` | Tolerates XMA voices without a context and buffers with an invalid packet index, which crashed or hung the audio decoder |
| `0004-gpu-fixes-and-diagnostics` | Invalidates GPU-side page state when physical memory is allocated (stale geometry after a level change), backs unassigned vertex streams (GPU hang with RADV), a null-safe string append, a register-info lookup table, and per-minute frame/stutter/upload diagnostics |
| `0005-vr-openxr-output` | Experimental OpenXR output, compiled only with `-DREXGLUE_VR_OPENXR=ON` and active only with `EDEN_VR_OPENXR=1` |
| `0006-gpu-memexport-lazy-readback` | `gpu.xenos.readback_memexport_lazy`: memexport readback that never waits for the GPU (the copy is picked up a few frames later). Needed because the game reads GPU-computed data on the CPU (projectile spawn points in Evolution) and the stock readback halves the frame rate |
| `0007-gpu-memexport-readback-changed-only` | The readback writes back to guest memory only the bytes the GPU actually changed. Writing back the whole range reverted fields the CPU had updated meanwhile and crashed Beauty, Passion, Journey and Hope |
| `0008-gpu-memexport-readback-batched-copies` | Queues the readback copies and issues one per destination buffer instead of one per export. On the Evolution final boss there are ~52 exports per frame and ~45 repeat a range, so the copies drop from ~48 MB to ~4 MB per frame. `EDEN_MEMEXPORT_BATCH=0` restores the previous behavior |
| `0009-d3d12-stutter-diagnostics` | Windows/D3D12: the same per-minute frame and stutter summary as the Vulkan part of 0004 |
| `0010-d3d12-diag-uploads-and-sync-pipelines` | Windows/D3D12: adds shared-memory uploads and pipelines created synchronously on the GPU thread to the stutter lines of 0009 |
| `0011-d3d12-memexport-readback-lazy-changed-only` | Windows/D3D12: port of 0006 (never stall on the readback) and 0007 (write back only what the GPU changed), with the same settings |
| `0012-gpu-hdr-exploration-tracing` | HDR groundwork, off by default: `EDEN_RT_FORMATS`, `EDEN_PS_SEQ_EVERY` and `EDEN_HDR_DUMP` trace render target formats, the pass order of a frame and resolves |
| `0013-gpu-hdr-prototype-common` | HDR, shared by both backends: `src/gpu/xenos/eden_hdr.h` (settings, the hashes of the game's final merge pass `fs_Merge3Weight`, the compose constants and the roll-off curve) |
| `0014-d3d12-hdr-prototype` | HDR on D3D12, only with `EDEN_HDR=1`: the final merge, which clips the FP16 scene into an 8-bit target, is drawn again into a host FP16 "shadow" texture, then composed over the SDR image into an scRGB swap chain |
| `0015-d3d12-hdr-shadow-follows-overlays` | HDR on D3D12: the shadow also follows the draws over the final merge (objects, particles, UI) with the same depth test |
| `0016-vulkan-hdr` | HDR on Vulkan: port of 0014 and 0015 (scRGB swap chain through `VK_EXT_swapchain_colorspace`, compose pass in SPIR-V). Falls back to SDR with one warning when the surface has no scRGB |
| `0017-xma-zero-capacity-output-buffer` | An XMA context kicked with an output buffer of 0 blocks is skipped instead of dividing by zero in `XMAContext::Work` (SIGFPE at the end of the Matrix boss, issue #1) |

The reasoning and measurements behind each change are in `docs/ARCHITECTURE.md` and `docs/DEVLOG.md`.

## `xbox-uwp/` — Xbox Series X|S (Developer Mode) port

Fifteen patches applied after `sdk/0001-0016`: the `REXGLUE_UWP` build option, the UWP
CoreWindow, XAudio2 and Windows.Gaming.Input back ends, the shader progress screen, the console workarounds and
HDR10 mode selection. Apply them in order with `git apply --ignore-whitespace`. What each one does, and how to build,
package and deploy, is in [docs/xbox.md](../docs/xbox.md).

## `gamescope/`

`gamescope-pipewire-enter.patch` adds `pw_loop_enter`/`pw_loop_leave` around gamescope's PipeWire loop. Without
it, with PipeWire 1.6 the capture thread blocks and never delivers frames. It is applied to gamescope 3.16.20 by
`containers/capture-gamescope.Dockerfile` and is only needed to record video of test runs.
