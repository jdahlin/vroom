#!/bin/sh
# The modernize steps of doc/PLAN-modernize.md: one module per run, its
# fix-its applied and checked by bench/refactor.py, the checks then held by
# .clang-tidy and bench/cxx-lint-baseline.json (--enforce).
#
#   src/tools/refactor/modernize.sh TITLE HEADER-RE PATH... [-- refactor.py options]
set -e
top=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$top"
title=$1
headers=$2
shift 2
paths=
while [ $# -gt 0 ] && [ "$1" != "--" ]; do
	paths="$paths $1"
	shift
done
[ "$1" = "--" ] && shift
checks=modernize-redundant-void-arg,modernize-use-bool-literals
checks=$checks,modernize-unary-static-assert,modernize-use-using,modernize-concat-nested-namespaces
checks=$checks,modernize-use-equals-default,modernize-use-equals-delete,modernize-use-override
checks=$checks,modernize-raw-string-literal,modernize-loop-convert,modernize-return-braced-init-list
checks=$checks,modernize-use-auto,modernize-use-std-bit
checks=$checks,modernize-type-traits,modernize-use-transparent-functors,modernize-use-structured-binding
checks=$checks,modernize-use-default-member-init,modernize-use-constraints,modernize-use-noexcept
checks=$checks,modernize-min-max-use-initializer-list,modernize-avoid-bind
checks=$checks,modernize-avoid-c-style-cast,modernize-use-designated-initializers,modernize-avoid-c-arrays
# the C++ front end keeps 0 for its index types (vtest check cxx-nullptr): NONULLPTR=1
[ -n "$NONULLPTR" ] || checks=$checks,modernize-use-nullptr
# its worklists grow while they are walked (postponed_bodies, pending_uses),
# which a range-for would miss or read after the storage moved: NOLOOP=1
if [ -n "$NOLOOP" ]; then
	checks=$(echo "$checks" | sed 's/,modernize-loop-convert//')
fi
# shellcheck disable=SC2086
exec python3 bench/refactor.py tidy "$checks" $paths --headers "$headers" \
	-j "${JOBS:-8}" --modes "${MODES:-c0,c2,x2}" --title "$title" \
	--reason "doc/PLAN-modernize.md: the module's modernize fix-its, applied by clang-tidy;
the checks hold from now on (.clang-tidy, bench/cxx-lint-baseline.json)." \
	--then "git checkout -- ':(glob)src/**/*.inc' && python3 src/tools/refactor/auto-sizeof.py" \
	--enforce "$checks" "$@"
# (the generated tables stay as their generators write them: a fix-it in an
# .inc file is undone before the build)
