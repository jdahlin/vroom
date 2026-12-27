#!/bin/sh
# pre-commit entry for the vtest source checks: runs `vtest --check NAME` when vtest is built (build/linux/src, build/src on macOS).
# CI's format-lint job (x86.yml) downloads the build, so vtest is there; `vtest --tests --preset generic` runs the same checks too.
for vtest in build/linux/src/vtest build/src/vtest; do
    # (a checkout shared with a container has both: the one that runs here)
    if [ -x "$vtest" ] && "$vtest" --help >/dev/null 2>&1; then
        exec "$vtest" --check "$@"
    fi
done
case $1 in
lint | syntax-audit)
    echo "vtest is not built, and nothing else runs check $1: cmake --preset vcc && cmake --build --preset vcc (in src/)" >&2
    exit 1
    ;;
esac
echo "vtest not built, so check $* is left to vtest --tests --preset generic"
