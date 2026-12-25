#!/bin/sh
# pre-commit entry for the vtest source checks: runs `vtest --check NAME` when vtest is built.
# CI's format-lint job (x86.yml) downloads the build, so vtest is there; `vtest --tests --preset generic` runs the same checks too.
if [ -x build/linux/src/vtest ]; then
    exec build/linux/src/vtest --check "$@"
fi
echo "vtest not built, so check $* is left to vtest --tests --preset generic"
