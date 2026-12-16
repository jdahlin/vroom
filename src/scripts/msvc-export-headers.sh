#!/bin/sh
# Copy the MSVC and Windows SDK headers of the Windows VM to build/msvc-win/N (git-ignored, not
# redistributable; N follows vcvars64's INCLUDE order) so the Linux v++ can compile for
# x86_64-pc-windows-msvc: v++ --target=x86_64-pc-windows-msvc -isystem build/msvc-win/0 ...
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
vm=${VM_DIR:-$HOME/vm/winmsvc}
out=$root/build/msvc-win
rm -rf "$out"; mkdir -p "$out"
cd "$vm"
./vm.sh ssh -o LogLevel=ERROR "& Z:\\src\\scripts\\msvc-export-headers.ps1" | tr -d '\r' > "$out/order.txt"
n=0
while read -r dir; do
    [ -n "$dir" ] || continue
    path=$(printf '%s' "$dir" | sed 's|\\|/|g; s|//*|/|g')
    scp -q -r -P 2222 -o UserKnownHostsFile=run/known_hosts -o LogLevel=ERROR \
        "Administrator@127.0.0.1:/$path" "$out/$n" || echo "not copied: $dir" >&2
    n=$((n + 1))
done < "$out/order.txt"
"$root/src/scripts/msvc-header-links.sh" "$out"
