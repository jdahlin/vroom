#!/bin/sh
# The migrations of doc/PLAN-cxx-style.md in order, replayable: run on a
# fresh branch from main (after a rebase, start again from main and rerun).
# Each step is a hand patch (patches/NN-*.patch, applied with git am) or a
# bench/refactor.py command that rewrites, checks and commits.  Stops at
# the first step that fails; `migrate.sh N` starts at step N.
#
#   src/tools/refactor/migrate.sh [FIRST] [-- refactor.py options]
set -e
top=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$top"
first=${1:-1}
[ $# -gt 0 ] && shift
[ "$1" = "--" ] && shift
here=src/tools/refactor
H='--headers=.*'   # refactor.py keeps the edits under src/
opts="-j ${JOBS:-8} --modes ${MODES:-c0,c2,x2} --commit $*"

n=0
step() {
	n=$((n + 1))
	[ $n -lt "$first" ] && return 0
	echo "=== step $n: $*"
	case $1 in
	patch) git am -q --3way "$here/patches/$2" ;;
	namespace)
		# the declarations of the tree as it is now, the module's map, then
		# the renames and the wrap as one checked commit
		d=build/refactor/decls; rm -rf $d; mkdir -p $d
		make -C src compile-commands >/dev/null
		python3 -c "import json;[print(e['file']) for e in json.load(open('compile_commands.json')) if e['file'].endswith('.cpp')]" |
			xargs -P "${JOBS:-8}" -n 20 sh -c 'build/refactor/vcc-rewrite list-decls -p . "$@" > '$d'/$$.txt 2>/dev/null' sh
		cat $d/*.txt | sort -u > build/refactor/decls.txt
		"$here/namespace.py" map "$2" build/refactor/decls.txt > "build/refactor/$2.map"
		bench/refactor.py rewrite rename src "$H" $opts --rule-arg="--map=$top/build/refactor/$2.map" \
			--then "$here/namespace.py wrap $2" ;;
	*) bench/refactor.py "$@" src "$H" $opts ;;
	esac
	echo "--- step $n done: $(git log -1 --format='%h %s')"
}

"$here/build.sh"   # always: the rules change with the steps
make -C src -j "${JOBS:-8}" vcc >/dev/null
make -C src compile-commands >/dev/null

# The order: hand fixes a rewrite needs come right before it; rewrites that
# only change tokens (nullptr, using) before those that move text (casts,
# struct spelling); conditional-to-if last, since it copies the other
# rewrites' results into its if/else.
step patch 01-unreachable-return.patch
step patch 02-files-compile-alone.patch
step tidy modernize-use-nullptr
step rewrite redundant-typedef
step tidy modernize-use-using
step tidy google-readability-casting
step rewrite struct-spelling
step rewrite conditional-to-if
echo "migrate: all $n steps done"
