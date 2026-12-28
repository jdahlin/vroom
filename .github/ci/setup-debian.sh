#!/bin/sh
# Tools for the premerge jobs in a Debian 13 container, arm64 or x86-64
# (GitHub's ubuntu-24.04-arm or ubuntu-24.04 runner with `container:
# debian:trixie`).  The same clang
# major as Homebrew's on the Mac and src/scripts/env/linux/Dockerfile, without what only
# the kernel build and phase 1 need (libclang, bison, flex, libelf ...).
#
#   .github/ci/setup-debian.sh          clang, lld, llvm tools, cmake, ninja, qemu, python3, ccache
#   .github/ci/setup-debian.sh win64    ... and Wine (Debian's) and the pinned llvm-mingw
#                               sysroot in work/llvm-mingw (x86-64 only)
#
# In the prebuilt CI image (.github/ci/Dockerfile, ghcr.io/jdahlin/vroom-ci) the
# installs already ran when the image was built: /etc/vroom-ci-image names the
# variant, and the script only does what must happen per job (the GITHUB_ENV
# and GITHUB_PATH exports, work/llvm-mingw, toolfp).  Without that file it
# installs everything, as in a plain debian:trixie container.
#
# Under Actions it also sets the step output `toolfp`: a hash of the versions
# of every tool whose output the harnesses' caches (clang references, passed
# objects, ccache) depend on, for the cache keys in .github/workflows/.
set -eu
LLVM=${LLVM_MAJOR:-23}
export DEBIAN_FRONTEND=noninteractive
prebuilt=
if [ -f /etc/vroom-ci-image ]; then
	if [ "$(cat /etc/vroom-ci-image)" != "${1:-base}" ]; then
		echo "setup-debian.sh: image is the '$(cat /etc/vroom-ci-image)' variant, not '${1:-base}'" >&2
		exit 1
	fi
	prebuilt=1
	echo "prebuilt CI image (${1:-base}): no installs"
fi
if [ -z "$prebuilt" ]; then
# a throwaway container: no fsync per unpacked file, no docs
echo force-unsafe-io > /etc/dpkg/dpkg.cfg.d/unsafe-io
printf 'path-exclude /usr/share/doc/*\npath-exclude /usr/share/man/*\npath-exclude /usr/share/locale/*\n' \
	> /etc/dpkg/dpkg.cfg.d/nodoc
apt-get update -q
apt-get install -y -q --no-install-recommends ca-certificates curl gnupg git
curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key | gpg --dearmor -o /usr/share/keyrings/llvm.gpg
echo "deb [signed-by=/usr/share/keyrings/llvm.gpg] http://apt.llvm.org/trixie/ llvm-toolchain-trixie-$LLVM main" \
	> /etc/apt/sources.list.d/llvm.list
apt-get update -q
apt-get install -y -q --no-install-recommends \
	clang-$LLVM clang-tidy-$LLVM clang-tools-$LLVM libclang-$LLVM-dev python3-yaml lld-$LLVM llvm-$LLVM libclang-rt-$LLVM-dev libc++-$LLVM-dev libc++abi-$LLVM-dev \
	g++ make cmake ninja-build python3 ccache file procps qemu-system-arm qemu-user ipxe-qemu xz-utils gdb
fi
# the harnesses find the tools through $LLVM (`$LLVM/bin`, default /usr) and PATH
if [ -n "${GITHUB_ENV:-}" ]; then
	echo "LLVM=/usr/lib/llvm-$LLVM" >> "$GITHUB_ENV"
	echo "/usr/lib/llvm-$LLVM/bin" >> "$GITHUB_PATH"
fi

# the WebAssembly targets' test runtime (`vtest SUITE --target wasm32|wasm64`,
# doc/PLAN-wasm.md W3): the image's wasm variant has node and emscripten's
# sysroot in /opt/vroom-ci/work; without the image a job that needs them runs
# `src/scripts/fetch-testsuites.sh emscripten node` itself (python3, curl, xz)
if [ -n "$prebuilt" ] && [ -d /opt/vroom-ci/work/emscripten ]; then
	top=$(cd "$(dirname "$0")/../.." && pwd)
	mkdir -p "$top/work"
	for d in emscripten node; do
		[ -e "$top/work/$d" ] || ln -s "/opt/vroom-ci/work/$d" "$top/work/$d"
	done
fi

if [ "${1:-}" = win64 ]; then
	# Debian 13's Wine (10.0; WineHQ's 11.0 runs on the Mac and the dev
	# hosts): its 64-bit loader is enough, the test programs are x86-64 only,
	# so no i386 architecture.  The harnesses take it from PATH (/usr/bin/wine).
	if [ -n "$prebuilt" ]; then
		# the image unpacked the sysroot in /opt/vroom-ci/work/llvm-mingw
		top=$(cd "$(dirname "$0")/../.." && pwd)
		mkdir -p "$top/work"
		[ -e "$top/work/llvm-mingw" ] || ln -s /opt/vroom-ci/work/llvm-mingw "$top/work/llvm-mingw"
	else
		apt-get install -y -q --no-install-recommends wine wine64 xz-utils
	fi
	# the MinGW-w64 sysroot, SHA-256 checked (in the image: finds it present);
	# without the image CI restores the tarball from its cache (keyed on the
	# pin) so that only the unpacking runs
	sh "$(dirname "$0")/../../src/scripts/fetch-testsuites.sh" llvm-mingw
fi

if [ -n "${GITHUB_OUTPUT:-}" ]; then
	B=/usr/lib/llvm-$LLVM/bin
	fp=$( {
		cat "$0"
		"$B/clang" --version; "$B/ld.lld" --version; qemu-system-aarch64 --version
		qemu-x86_64 --version
		if [ "${1:-}" = win64 ]; then wine --version; grep '^MINGW_' "$(dirname "$0")/../../src/scripts/fetch-testsuites.sh"; fi
	} 2>&1 | sha256sum | cut -c1-16)
	echo "toolfp=$fp" >> "$GITHUB_OUTPUT"
	echo "tool fingerprint $fp"
fi
