#!/bin/sh
# The migrations of doc/PLAN-cxx-style.md in order, replayable: run on a
# fresh branch from main (after a rebase, start again from main and rerun).
# Each step is one commit: a hand patch (patches/NN-*.patch, git am) or a
# bench/refactor.py rewrite that edits, checks and commits with the step's
# title and reason.  Stops at the first step that fails; `migrate.sh N`
# starts at step N.
#
#   src/tools/refactor/migrate.sh [FIRST] [-- refactor.py options]
set -e
top=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$top"
first=${1:-1}
[ $# -gt 0 ] && shift
[ "$1" = "--" ] && shift
here=src/tools/refactor
H='--headers=.*' # refactor.py keeps the edits under src/
opts="-j ${JOBS:-8} --modes ${MODES:-c0,c2,x2} --commit $*"

n=0
# step KIND ARG TITLE REASON
step() {
	n=$((n + 1))
	[ $n -lt "$first" ] && return 0
	echo "=== step $n: $1 $2"
	case $1 in
	patch) git am -q --3way "$here/patches/$2" ;;
	tidy | rewrite) bench/refactor.py "$1" "$2" src "$H" $opts --title "$3" --reason "$4" ;;
	esac
	echo "--- step $n done: $(git log -1 --format='%h %s')"
}

"$here/build.sh" # always: the rules change with the steps
make -C src -j "${JOBS:-8}" vcc >/dev/null
make -C src compile-commands VCC_UNITY= >/dev/null

# The order: hand fixes a rewrite needs come right before it; rewrites that
# only change tokens (nullptr) before those that move text; typedefs of
# structs before modernize-use-using, which mangles them; casts after the
# type spellings are final; conditional-to-if last, since it copies the
# other rewrites' results into its if/else.
step patch 01-unreachable-return.patch
step patch 02-files-compile-alone.patch

step tidy modernize-use-nullptr \
	"Use nullptr instead of NULL and 0 for null pointers" \
	"NULL is an integer constant in C++: it converts to int and takes part in
integer overloads and template deduction, and 0 hides that a pointer is
meant.  nullptr has its own type and converts only to pointers
(PLAN-cxx-style 2.3, Core Guidelines ES.47).  A token-for-token rewrite:
the generated code cannot change, which vcc-same.py confirms."

step rewrite redundant-typedef \
	"Drop the C typedef from struct, union and enum definitions" \
	"typedef struct X { ... } X; and typedef struct { ... } X; are C's way to
make X usable without the keyword.  In C++ a class, union or enum name is
a type name already, so the typedef is noise, and for the anonymous form
the typedef was the type's only name.  struct X { ... }; is the same
type with the same linkage name, so mangled symbols do not change.
Comes before modernize-use-using, which rewrites these forms into
overlapping edits."

step tidy modernize-use-using \
	"Use alias declarations instead of typedef" \
	"using X = T; reads left to right, the name first, and is the only form
that can be a template (PLAN-cxx-style 2.3, Core Guidelines T.43).  The
typedefs left after the previous step name a pointer, function or
other existing type; the alias is the same type."

step tidy google-readability-casting \
	"Use named casts instead of C-style casts" \
	"A C cast picks whichever of static_cast, const_cast and reinterpret_cast
makes the code compile, so it hides a conversion that drops const or
reinterprets memory.  A named cast says which one is meant and can be
searched for (PLAN-cxx-style 2.3, Core Guidelines ES.49, LLVM, Google).
clang-tidy rewrites the casts whose kind it can tell; what remains is
listed for hand work.  The conversions are the same, so the code is."

step rewrite struct-spelling \
	"Write class types without the struct, union or enum keyword" \
	"struct X *p is C's spelling; in C++ the keyword is needed only where an
ordinary name hides the type (struct stat next to stat()), and those
uses keep it.  Removing it everywhere else makes the later CamelCase and
namespace renames touch one token per use.  Only spelling changes."

step rewrite conditional-to-if \
	"Replace the conditional operator in returns and assignments with if/else" \
	"The style has no conditional operator (PLAN-cxx-style 2.3): nested
ones are hard to read and both branches are converted to a common type
silently.  return c ? a : b; and x = c ? a : b; in a block become
if/else with the same evaluation; every other use is listed for hand
work.  Last, so that its copies of the operands carry the earlier
rewrites."
echo "migrate: all $n steps done"
