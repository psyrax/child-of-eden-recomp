#!/bin/bash
# Copies the notices of everything the release holds in binary form: collect_licenses.sh <sdk> <release>/licenses
# Runs inside the toolchain image (build_release.sh). A missing notice stops the build.
set -euo pipefail
S="$1"; T="$S/thirdparty"; O="$2"; mkdir -p "$O"
cp "$S/LICENSE" "$O/rexglue-sdk.txt"
cp "$T/FFmpeg/COPYING.LGPLv2.1" "$O/FFmpeg-LGPL-2.1.txt"; cp "$T/FFmpeg/LICENSE.md" "$O/FFmpeg-LICENSE.md"
cp "$T/FFmpeg/COPYING.GPLv2" "$O/ppc-dis-GPL-2.txt"   # thirdparty/disasm (GNU binutils), linked into sdk/bin/rexglue
cp "$T/libmspack/libmspack/COPYING.LIB" "$O/libmspack-LGPL-2.1.txt"
for p in cli11/LICENSE excrypt/LICENSE glslang/LICENSE.txt imgui/LICENSE.txt inja/LICENSE sdl3/LICENSE.txt simde/COPYING spdlog/LICENSE tomlplusplus/LICENSE xxHash/LICENSE; do
  cp "$T/$p" "$O/${p%%/*}.txt"
done
# These carry their notice in the source file itself.
cp "$T/tlsf/tlsf.h" "$O/tlsf.h.txt"; cp "$T/renderdoc/renderdoc_app.h" "$O/renderdoc_app.h.txt"
sed -n 1,60p "$T/dxbc/DXBCChecksum.cpp" > "$O/DXBCChecksum.txt"
sed -n '/^This software is available under 2 licenses/,$p' "$T/stb/stb_image.h" > "$O/stb_image.txt"; [ -s "$O/stb_image.txt" ]
{ sed -n 1,7p "$T/inja/third_party/include/nlohmann/json.hpp"; echo; sed -n '/^Permission is hereby granted/,$p' "$T/imgui/LICENSE.txt"; } > "$O/nlohmann-json.txt"
grep -q Lohmann "$O/nlohmann-json.txt" && grep -q "Permission is hereby granted" "$O/nlohmann-json.txt"
sed -n 1,22p /usr/local/include/vk_mem_alloc.h > "$O/VulkanMemoryAllocator.txt"
P="libc6-dev linux-libc-dev libstdc++-14-dev libgcc-14-dev libc6 libgcc-s1 libstdc++6"
for p in $P; do cp "/usr/share/doc/$p/copyright" "$O/$p.txt"; done
{
  cat <<'N'
Where the source of every binary in this release is

- sdk/ (rexglue-sdk v0.11.0 with our patches, and the libraries linked into it: FFmpeg, libmspack, SDL3, glslang, the
  GNU binutils PowerPC disassembler, ...): the file named "...-sdk-source.tar.xz" attached to the same GitHub release.
  It is the exact tree the binaries were built from; build_release.sh has the build commands. You may rebuild any
  sdk/lib/*.so from it, changed or not, and use it in place of ours.
- game/, tools/ and the scripts: https://github.com/psyrax/child-of-eden-recomp (tools/launcher/).
- toolchain/ (clang, lld, ninja): the upstream commits pinned in tools/launcher/toolchain.Dockerfile, unmodified.
- sysroot/ (glibc, libstdc++, libgcc, kernel headers): unmodified files of these Ubuntu 24.04 packages. Their source
  is at https://launchpad.net/ubuntu/+source/<source package>/<version>:
N
  dpkg-query -W -f '  ${binary:Package} ${Version} (source: ${source:Package} ${source:Version})\n' $P
} > "$O/SOURCES.txt"
[ "$(find "$O" -type f -size 0 | wc -l)" = 0 ] || { echo "ERROR: empty notice in $O" >&2; exit 1; }
