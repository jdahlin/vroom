#!/bin/sh
# Copy the MSVC and Windows SDK headers of the Windows VM to build/msvc-win/N (git-ignored, not
# redistributable; N follows vcvars64's INCLUDE order) so the Linux vpp can compile for
# x86_64-pc-windows-msvc: vpp --target=x86_64-pc-windows-msvc -isystem build/msvc-win/0 ...
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
vm=${VM_DIR:-$HOME/vm/winmsvc}
out=$root/build/msvc-win
rm -rf "$out"; mkdir -p "$out"
cd "$vm"
./vm.sh ssh -o LogLevel=ERROR "& Z:\\bench\\msvc-export-headers.ps1" | tr -d '\r' > "$out/order.txt"
n=0
while read -r dir; do
    [ -n "$dir" ] || continue
    path=$(printf '%s' "$dir" | sed 's|\\|/|g; s|//*|/|g')
    scp -q -r -P 2222 -o UserKnownHostsFile=run/known_hosts -o LogLevel=ERROR \
        "Administrator@127.0.0.1:/$path" "$out/$n" || echo "not copied: $dir" >&2
    n=$((n + 1))
done < "$out/order.txt"
# Windows' file system ignores case, Linux's does not: a lower-case name for every header with capitals
find "$out" -type f -name '*[A-Z]*' | while read -r f; do
    d=$(dirname "$f"); b=$(basename "$f" | tr 'A-Z' 'a-z')
    [ -e "$d/$b" ] || ln -s "$(basename "$f")" "$d/$b"
done
# ... and the other way: a name an #include spells with other capitals than the file has
grep -rhoE '^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"][^>"]+[>"]' "$out" 2>/dev/null |
    sed -E 's/^[^<"]*[<"]//; s/[>"]$//' | sort -u | while read -r name; do
    for d in "$out"/[0-9]*; do
        [ -e "$d/$name" ] && continue 2
    done
    lower=$(printf '%s' "$name" | tr 'A-Z' 'a-z')
    for d in "$out"/[0-9]*; do
        if [ -e "$d/$lower" ]; then
            mkdir -p "$(dirname "$d/$name")"
            ln -s "$(basename "$lower")" "$d/$name" 2>/dev/null || true
            break
        fi
    done
done
