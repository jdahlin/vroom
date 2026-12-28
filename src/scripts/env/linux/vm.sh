#!/bin/bash
# Run a command in a Debian 13 arm64 virtual machine on an Apple Silicon Mac:
# qemu-system-aarch64 with -accel hvf (native speed, no emulation, no Docker),
# with the tools of CI's arm64 job (.github/ci/setup-debian.sh).
#
#   src/scripts/env/linux/vm.sh up       # once: image, disk, boot, tools (~3 min); later: boot
#   src/scripts/env/linux/vm.sh 'cd src && cmake --preset vcc && cmake --build --preset vcc'
#   src/scripts/env/linux/vm.sh build/linux/src/vtest --tests -j 8
#   src/scripts/env/linux/vm.sh down     # power off; the disk stays
#
# Every command first copies the checkout's files (tracked and new, not the
# ignored ones) to ~/vroom in the guest and starts there; build/ and work/
# are the guest's own.  The arguments are one shell command line.  Needs
# Homebrew's qemu.  Everything is in ~/.cache/vroom-vm: delete it to start over.
#
# The CPU is the Mac's: no SVE on Apple Silicon, so the tests that say
# `cpu-has=sve` are dropped here and run on CI's machines.
set -eu
R=$(cd "$(dirname "$0")/../../../.." && pwd)
V=$HOME/.cache/vroom-vm
PORT=2222
IMAGE=debian-13-genericcloud-arm64.qcow2
URL=https://cloud.debian.org/images/cloud/trixie/latest
SSH="ssh -q -p $PORT -i $V/id -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=5"

guest() {
	$SSH vroom@127.0.0.1 "$@"
}

running() {
	[ -f "$V/qemu.pid" ] && kill -0 "$(cat "$V/qemu.pid")" 2>/dev/null
}

create() {
	mkdir -p "$V/seed"
	curl -fL -o "$V/$IMAGE.part" "$URL/$IMAGE"
	want=$(curl -fsSL "$URL/SHA512SUMS" | awk -v f="$IMAGE" '$2 == f { print $1 }')
	[ "$want" = "$(shasum -a 512 "$V/$IMAGE.part" | cut -d' ' -f1)" ] ||
		{ echo "vm.sh: $IMAGE: SHA-512 mismatch" >&2; exit 1; }
	mv "$V/$IMAGE.part" "$V/$IMAGE"
	[ -f "$V/id" ] || ssh-keygen -q -t ed25519 -N '' -C vroom-vm -f "$V/id"
	printf 'instance-id: vroom-vm\nlocal-hostname: vroom-vm\n' > "$V/seed/meta-data"
	cat > "$V/seed/user-data" <<-EOF
	#cloud-config
	users:
	  - name: vroom
	    shell: /bin/bash
	    sudo: ALL=(ALL) NOPASSWD:ALL
	    ssh_authorized_keys: ["$(cat "$V/id.pub")"]
	EOF
	rm -f "$V/seed.iso"
	hdiutil makehybrid -quiet -iso -joliet -default-volume-name cidata -o "$V/seed.iso" "$V/seed"
	qemu-img create -q -f qcow2 -F qcow2 -b "$IMAGE" "$V/disk.qcow2" 40G
}

boot() {
	firmware=$(dirname "$(command -v qemu-system-aarch64)")/../share/qemu/edk2-aarch64-code.fd
	qemu-system-aarch64 -M virt -accel hvf -cpu host -smp "$(sysctl -n hw.perflevel0.physicalcpu)" -m 12G \
		-display none -serial "file:$V/console.log" \
		-drive if=pflash,format=raw,readonly=on,file="$firmware" \
		-drive if=virtio,file="$V/disk.qcow2",discard=unmap,cache=unsafe \
		-drive if=virtio,format=raw,readonly=on,file="$V/seed.iso" \
		-device virtio-rng-pci -nic user,model=virtio,hostfwd=tcp:127.0.0.1:$PORT-:22 \
		-daemonize -pidfile "$V/qemu.pid"
	for _ in $(seq 60); do
		guest true && return
		sleep 1
	done
	echo "vm.sh: no answer from the guest; its console is $V/console.log" >&2
	exit 1
}

# the checkout's files to the guest; a file that is gone here goes there too
# (the guest's index is the list of what the last copy brought)
sync_checkout() {
	(cd "$R" && git ls-files -z -co --exclude-standard | grep -zv '\.DS_Store$' |
		while IFS= read -r -d '' f; do [ ! -e "$f" ] || printf '%s\0' "$f"; done) > "$V/files" 2>/dev/null
	guest 'mkdir -p vroom && cd vroom && { [ -d .git ] || git init -q; } && export LC_ALL=C &&
		sort -z > /tmp/want && git ls-files -z | sort -z | comm -z -23 - /tmp/want | xargs -0r rm -f' < "$V/files"
	rsync -a --from0 --files-from="$V/files" -e "$SSH" "$R/" vroom@127.0.0.1:vroom/
	guest 'cd vroom && git add -A'
}

case ${1:-} in
'')
	sed -n '2,/^set -eu/p' "$0" | sed '$d; s/^# \{0,1\}//'
	exit 2
	;;
up)
	[ -f "$V/disk.qcow2" ] || create
	running || boot
	if ! guest test -f tools-installed; then
		guest 'cloud-init status --wait >/dev/null; cat > setup-debian.sh' < "$R/.github/ci/setup-debian.sh"
		guest 'sudo sh setup-debian.sh && sudo apt-get install -y -q rsync && touch tools-installed' \
			> "$V/setup.log" 2>&1 || { tail -20 "$V/setup.log" >&2; exit 1; }
	fi
	;;
down)
	! running || guest sudo poweroff || true
	;;
*)
	running || { echo "vm.sh: not running: vm.sh up" >&2; exit 1; }
	sync_checkout
	guest "cd vroom && export LLVM=/usr/lib/llvm-23 PATH=/usr/lib/llvm-23/bin:\$PATH && $*"
	;;
esac
