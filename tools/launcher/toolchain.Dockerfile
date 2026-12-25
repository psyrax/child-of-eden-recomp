# Portable toolchain and base image for the launcher release (see tools/launcher/README.md).
# Base: Ubuntu 24.04 (glibc 2.39, libstdc++ 14), so the result runs on systems from 2024 on.
# clang, lld and ninja are built from the official sources at pinned commits. Nothing prebuilt is redistributed except
# the C/C++ development files of the distribution (glibc, libstdc++, kernel headers), which become the sysroot.
# Build (from the repo root): docker build -t eden-recomp:launcher-toolchain -f tools/launcher/toolchain.Dockerfile tools/launcher
FROM ubuntu:24.04 AS base
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates git cmake ninja-build python3-minimal python3 pkg-config xz-utils g++-14 libstdc++-14-dev binutils file \
  && rm -rf /var/lib/apt/lists/*

FROM base AS toolchain
ARG LLVM_TAG=llvmorg-21.1.8
ARG LLVM_COMMIT=2078da43e25a4623cab2d0d60decddf709aaea28
ARG NINJA_TAG=v1.13.2
ARG JOBS=8
RUN git clone --quiet --depth 1 --branch $LLVM_TAG https://github.com/llvm/llvm-project /src/llvm \
  && test "$(git -C /src/llvm rev-parse HEAD)" = "$LLVM_COMMIT"
# Separate layers, so that a host reset does not lose the finished stage.
RUN cmake -S /src/llvm/llvm -B /b/llvm -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/toolchain \
    -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 \
    -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=X86 -DLLVM_DEFAULT_TARGET_TRIPLE=x86_64-linux-gnu \
    -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_LIBEDIT=OFF \
    -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_DOCS=OFF \
    -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DLLVM_STATIC_LINK_CXX_STDLIB=ON -DLLVM_PARALLEL_LINK_JOBS=2 \
    -DLLVM_DISTRIBUTION_COMPONENTS="clang;clang-resource-headers;lld" \
  && cmake --build /b/llvm -j $JOBS --target distribution \
  && cmake --build /b/llvm --target install-distribution-stripped && rm -rf /b/llvm
RUN git clone --quiet --depth 1 --branch $NINJA_TAG https://github.com/ninja-build/ninja /src/ninja \
  && cmake -S /src/ninja -B /b/ninja -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_CXX_COMPILER=g++-14 \
    -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" \
  && cmake --build /b/ninja -j $JOBS --target ninja && install -s -m 755 /b/ninja/ninja /opt/toolchain/bin/ninja
RUN mkdir -p /opt/toolchain/licenses && cp /src/llvm/llvm/LICENSE.TXT /opt/toolchain/licenses/LLVM.txt \
  && cp /src/ninja/COPYING /opt/toolchain/licenses/ninja.txt

# Image that builds the SDK, the codegen tool and the helper for the release.
FROM base
RUN apt-get update && apt-get install -y --no-install-recommends libvulkan-dev libvulkan-memory-allocator-dev glslang-tools \
    libasound2-dev libpulse-dev libgtk-3-dev libx11-xcb-dev libxss-dev libwayland-dev libwayland-bin wayland-protocols \
    libxkbcommon-dev libdecor-0-dev libpipewire-0.3-dev && rm -rf /var/lib/apt/lists/*
# rexglue-sdk needs Vulkan headers >= 1.4.313 on x86_64 and Ubuntu 24.04 ships 1.3.275: headers only, from Khronos/AMD.
RUN git clone --quiet --depth 1 --branch v1.4.341 https://github.com/KhronosGroup/Vulkan-Headers /src/vkh \
  && test "$(git -C /src/vkh rev-parse HEAD)" = b5c8f996196ba4aa6d8f97e52b5d3b6e70f7e4e2 \
  && cmake -S /src/vkh -B /b/vkh -G Ninja -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_INSTALL_PREFIX=/usr/local && cmake --install /b/vkh \
  && git clone --quiet --depth 1 --branch v3.3.0 https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator /src/vma \
  && test "$(git -C /src/vma rev-parse HEAD)" = 1d8f600fd424278486eade7ed3e877c99f0846b1 \
  && install -m 644 /src/vma/include/vk_mem_alloc.h /usr/local/include/ && rm -rf /src /b
COPY --from=toolchain /opt/toolchain /opt/toolchain
ENV CC=/opt/toolchain/bin/clang CXX=/opt/toolchain/bin/clang++ PATH=/opt/toolchain/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
