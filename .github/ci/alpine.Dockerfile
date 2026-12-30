# The musl job's host (.github/workflows/musl.yml, cmake --workflow --preset musl):
# Alpine with clang 23, the same major version as .github/ci/Dockerfile's.  vcc is
# built and its C suites run here, so that what glibc alone provides
# (__data_start, __libc_malloc, its <sys/socket.h> macros) stays out of the
# paths every Linux host takes.
# (clang23-extra-tools: clang-scan-deps, for the C++ modules)
FROM alpine:3.25
RUN apk add --no-cache clang23 clang23-extra-tools lld23 llvm23 compiler-rt build-base cmake \
        ninja-build python3 git linux-headers qemu-system-aarch64
ENV PATH=/usr/lib/llvm23/bin:/usr/lib/ninja-build/bin:$PATH
