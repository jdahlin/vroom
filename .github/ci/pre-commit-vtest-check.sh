#!/bin/sh
# pre-commit entry for the vtest source checks: runs `vtest check NAME` when vtest is built.
# The format job builds nothing; ctest (preset generic) runs the same checks there.
if [ -x build/linux/src/vtest ]; then
    exec build/linux/src/vtest check "$@"
fi
echo "vtest not built, so check $* is left to ctest --preset generic"
