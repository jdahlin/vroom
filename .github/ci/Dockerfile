# The premerge jobs' container (.github/workflows/ci-image.yml publishes it as
# ghcr.io/jdahlin/vroom-ci:TAG-VARIANT, TAG from .github/ci/image-tag.sh): Debian 13
# with what .github/ci/setup-debian.sh installs, so that a job pulls one image instead
# of installing from apt.llvm.org and Debian every run.
#
#   docker build -f .github/ci/Dockerfile .                          base (arm64 or amd64)
#   docker build -f .github/ci/Dockerfile --build-arg VARIANT=win64 .   + Wine, llvm-mingw (amd64)
#   docker build -f .github/ci/Dockerfile --build-arg VARIANT=wasm .    + node, emscripten's sysroot (amd64)
#   docker build -f .github/ci/Dockerfile --build-arg BASE=gcc:15-trixie .   Debian 13 with GCC 15 as gcc and g++ (amd64)
#
# In the image setup-debian.sh finds /etc/vroom-ci-image and only does its
# per-job part (exports, work/llvm-mingw link, toolfp).
ARG BASE=debian:trixie
FROM ${BASE}
ARG VARIANT=base
COPY .github/ci/setup-debian.sh /opt/vroom-ci/.github/ci/setup-debian.sh
COPY src/scripts/fetch-testsuites.sh /opt/vroom-ci/src/scripts/fetch-testsuites.sh
RUN set -eu; \
    if [ "$VARIANT" = win64 ]; then a=win64; else a=; fi; \
    cd /opt/vroom-ci && sh .github/ci/setup-debian.sh $a; \
    rm -f work/llvm-mingw/*.tar.xz; \
    # wasm: the WebAssembly targets' test runtime (doc/PLAN-wasm.md W3): node and
    # emscripten's sysroot, then only what the tests read of it (the
    # libraries of fetch-testsuites.sh's EMSCRIPTEN_LIBS, the headers, the
    # table of struct offsets); emscripten's own clang and the other
    # library variants, ~1.4 GB, go
    if [ "$VARIANT" = wasm ]; then \
        sh src/scripts/fetch-testsuites.sh emscripten node emscripten-prune; \
        rm -rf work/node/include work/node/share work/node/lib work/node/*.md; \
    fi; \
    # what no job runs, ~0.8 GB of the pull: qemu-user's other emulators
    # (the harnesses run qemu-aarch64 and qemu-x86_64), libclang-dev's static
    # libraries (vcc-rewrite links the shared libclang-cpp and libLLVM), and
    # two big LLVM tools
    find /usr/bin -name 'qemu-*' ! -name qemu-aarch64 ! -name qemu-x86_64 \
        ! -name 'qemu-system-*' ! -name qemu-img -type f -delete; \
    rm -f /usr/lib/llvm-*/lib/libclang*.a /usr/lib/llvm-*/lib/libLLVM*.a \
        /usr/lib/llvm-*/bin/llvm-exegesis /usr/lib/llvm-*/bin/c-index-test; \
    rm -rf /usr/share/locale/* /usr/share/doc/* /usr/share/man/*; \
    # libclang.so (the C API: only c-index-test and Python's bindings use
    # it), qemu-system-arm (32-bit; the boot tests use qemu-system-aarch64)
    # and the 32-bit x86 runtimes (no job targets i386)
    rm -f /usr/lib/*-linux-gnu/libclang-[0-9]*.so* /usr/lib/llvm-*/lib/libclang.so* \
        /usr/bin/qemu-system-arm /usr/lib/llvm-*/lib/clang/*/lib/linux/*i386* \
        /usr/lib/llvm-*/lib/clang/*/lib/linux/*i686*; \
    rm -rf /usr/lib32; \
    apt-get clean; rm -rf /var/lib/apt/lists/*; \
    echo "$VARIANT" > /etc/vroom-ci-image
