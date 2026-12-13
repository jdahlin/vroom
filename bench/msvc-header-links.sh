#!/bin/sh
# msvc-header-links.sh DIR: case-fix links in the MSVC/SDK headers exported to DIR/N (msvc-export-headers.sh, or the
# CI artifact of msvc.yml).  Windows' file system ignores case, Linux's does not.
set -eu
out=${1:?usage: msvc-header-links.sh DIR}
# a lower-case name for every header with capitals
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
