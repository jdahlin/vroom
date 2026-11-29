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
# step KIND ARG TITLE REASON [CHECKS]: CHECKS hold the step's result from
# then on (.clang-tidy and the lint baseline, in the step's commit)
step() {
	n=$((n + 1))
	[ $n -lt "$first" ] && return 0
	echo "=== step $n: $1 $2"
	case $1 in
	patch) git am -q --3way "$here/patches/$2" ;;
	tidy | rewrite) bench/refactor.py "$1" "$2" src "$H" $opts ${NOSYM:+--no-symbols} --title "$3" --reason "$4" ${5:+--enforce "$5"} ;;
	script) bench/refactor.py script "$2" -j "${JOBS:-8}" --modes "${MODES:-c0,c2,x2}" --commit --title "$3" --reason "$4" ${5:+--enforce "$5"} ;;
	namespace)
		# the declarations of the tree as it is now, the module's map, then
		# the renames and the wrap as one checked commit
		d=build/refactor/decls
		rm -rf $d
		mkdir -p $d
		db=$(python3 -c "import sys; sys.path.insert(0, 'bench'); from hostenv import BUILD; print(BUILD)")
		python3 -c "import json,sys; [print(e['file']) for e in json.load(open(sys.argv[1])) if e['file'].endswith('.cpp')]" "$db/compile_commands.json" |
			xargs -P "${JOBS:-8}" -n 20 sh -c 'build/refactor/vcc-rewrite list-decls -p "$0" "$@" > '"$d"'/$$.txt 2>/dev/null' "$db"
		cat $d/*.txt | sort -u >build/refactor/decls.txt
		"$here/namespace.py" map "$2" build/refactor/decls.txt >"build/refactor/$2.map"
		# hand changes that only make sense once the module is renamed
		# the library's types have no module prefix the cautious test rename
		# would take (vbuffer, vregion): rename every mapped name there
		tests=
		case $2 in common | port) tests="python3 $here/testrename.py build/refactor/$2.map" ;; esac
		after=
		[ -f "$here/patches/after-$2.diff" ] && after="$here/patches/after-$2.diff"
		bench/refactor.py rewrite rename src "$H" $opts --rule-arg="--map=$top/build/refactor/$2.map" \
			--rule-arg="--module-files=$("$here/namespace.py" files-regex "$2")" \
			--namespace "$2" --rename-map "build/refactor/$2.map" \
			--then "$here/namespace.py wrap $2${after:+ && git apply $after}${tests:+ && $tests}" --title "$3" --reason "$4" ${5:+--enforce "$5"} ;;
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
step patch 03-unreachable-return-worker.patch
step patch 04-environ-file-scope.patch
step patch 05-tests-as-cxx.patch
step patch 06-driver-forward-diag-sink.patch
step patch 07-codegen-forward-walk-state.patch

step tidy modernize-use-nullptr \
	"Use nullptr instead of NULL and 0 for null pointers" \
	"NULL is an integer constant in C++: it converts to int and takes part in
integer overloads and template deduction, and 0 hides that a pointer is
meant.  nullptr has its own type and converts only to pointers
(PLAN-cxx-style 2.3, Core Guidelines ES.47).  A token-for-token rewrite:
the generated code cannot change, which vcc-same.py confirms." \
	"modernize-use-nullptr"

step rewrite redundant-typedef \
	"Drop the C typedef from struct, union and enum definitions" \
	"typedef struct X { ... } X; and typedef struct { ... } X; are C's way to
make X usable without the keyword.  In C++ a class, union or enum name is
a type name already, so the typedef is noise, and for the anonymous form
the typedef was the type's only name.  struct X { ... }; is the same
type with the same linkage name, so mangled symbols do not change.
Comes before modernize-use-using, which rewrites these forms into
overlapping edits."

step rewrite typedef-to-using \
	"Use alias declarations instead of typedef" \
	"using X = T; reads left to right, the name first, and is the only form
that can be a template (PLAN-cxx-style 2.3, Core Guidelines T.43).  The
typedefs left after the previous step name a pointer, function or
other existing type; the alias is the same type.  vcc-rewrite's rule,
not clang-tidy's modernize-use-using, which prints the type again and
drops the const of typedef const char *(*f)(...)." \
	"modernize-use-using"

step rewrite named-casts \
	"Use named casts instead of C-style casts" \
	"A C cast picks whichever of static_cast, const_cast and reinterpret_cast
makes the code compile, so it hides a conversion that drops const or
reinterprets memory.  A named cast says which one is meant and can be
searched for (PLAN-cxx-style 2.3, Core Guidelines ES.49, LLVM, Google).
vcc-rewrite's rule picks the cast from clang's analysis of each
conversion and keeps the operand's text: static_cast for arithmetic,
enum and void * conversions, reinterpret_cast between integers and
pointers or unrelated pointers, const_cast where only const goes, and
const_cast of a static_cast or reinterpret_cast where both happen, so
the dropped const stays visible.  (void)x stays.  Not clang-tidy's
google-readability-casting, which wrote reinterpret_cast for casts that
drop const and broke the parentheses of nested casts." \
	"cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-reinterpret-cast"

step rewrite struct-spelling \
	"Write class types without the struct, union or enum keyword" \
	"struct X *p is C's spelling; in C++ the keyword is needed only where an
ordinary name hides the type (struct stat next to stat()), and those
uses keep it.  Removing it everywhere else makes the later CamelCase and
namespace renames touch one token per use.  Only spelling changes."

step namespace ld \
	"Put the ELF linker in namespace ld; its types in CamelCase" \
	"Every name of the linker carried the prefix ld_ so that it could not
collide in a unity TU (STYLE.md).  A namespace does that job and the
compiler checks it: inside the linker the names lose the prefix
(ld_symbol_find is symbol_find), outside they are ld::symbol_find.
Types become CamelCase in the same commit (ld_context is ld::Context,
PLAN-cxx-style 2.1, decision 2), so each name changes once.  A name
whose rest would be a library name or keyword (ld_main) keeps it.  The
PE and Mach-O linkers and the arm64 and x86-64 relocation code are
parts of the same unity TU and move with it.  Symbols change only by
the ld:: and the renames of the map, which the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace driver \
	"Put the driver in namespace driver; its types in CamelCase" \
	"The driver's names carried the prefix driver_ to stay apart in the
unity TUs; the namespace does that.  Types in CamelCase (PLAN-cxx-style
2.1).  A prototype of another module's function in a driver header stays
global.  Symbols change only by driver:: and the map's renames, which
the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace vccd \
	"Put vccd in namespace vccd; its types in CamelCase" \
	"The server's names carried the prefix vccd_ to stay apart; the
namespace does that.  Types in CamelCase (PLAN-cxx-style 2.1).  main()
stays outside the namespace.  Symbols change only by vccd:: and the map's
renames, which the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace vir \
	"Put VIR in namespace vir; its types in CamelCase" \
	"The prefix vir_ kept VIR's names apart in the unity TUs; the namespace
does that and the compiler checks it (vir_block is vir::Block,
vir_function_compact is vir::function_compact).  The enumerators of its
plain enums move with them and are written vir::VIR_OP_ADD outside the
namespace until enum class (a later step).  A forward declaration of a
VIR type in another module (struct vir_function; in codegen) becomes
namespace vir { struct Function; }.  Symbols change only by vir:: and
the map's renames, which the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace obj \
	"Put the in-memory object in namespace obj; its types in CamelCase" \
	"The module's names move from a prefix to a namespace the compiler
checks, and its types become CamelCase (PLAN-cxx-style 2.1).  The ELF,
COFF and Mach-O writers and the fixups are parts of it and move with it.
Symbols change only by obj:: and the map's renames, which the check
verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace lex \
	"Put the lexer in namespace lex; its types in CamelCase" \
	"The lexer's names move from the prefix lex_ to a namespace the
compiler checks, types in CamelCase (PLAN-cxx-style 2.1).  The header the
assembly includes stays global.  Symbols change only by lex:: and the
map's renames, which the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace as \
	"Put the assembler in namespace as; its types in CamelCase" \
	"The assembler's names move from the prefix as_ to a namespace the
compiler checks, types in CamelCase (PLAN-cxx-style 2.1).  The arm64 and
x86-64 operand parsers and the Apple dialect translation are parts of it.
Symbols change only by as:: and the map's renames, which the check
verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace pp \
	"Put the preprocessor and diagnostics in namespace pp; types in CamelCase" \
	"The preprocessor's names move from the prefix pp_ to a namespace the
compiler checks, types in CamelCase (PLAN-cxx-style 2.1); struct pp,
its context, is pp::Context.  diag/ is compiled as part of the module and
moves with it, keeping its diag_ names.  Names whose short form is a
library function (pp_open, pp_close) keep the prefix.  Symbols change
only by pp:: and the map's renames, which the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace utils \
	"Put the build utilities in namespace utils; their types in CamelCase" \
	"The archiver, fixdep and the recipe shell that run inside vccd move
from their prefixes ar_, fixdep_ and shell_ to a namespace the compiler
checks, types in CamelCase (PLAN-cxx-style 2.1).  Functions named in
VCLEANUP() keep their names, since cleanup() takes a plain identifier.
Symbols change only by utils:: and the map's renames, which the check
verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace common \
	"Put the shared library in namespace common; its types in CamelCase" \
	"The library's v prefix (vbuffer_append, vregion) did the job of a
namespace by hand; it becomes common::buffer_append and common::Region
(PLAN-cxx-style 2.1: a namespace per module).  The headers that are
macro, cleanup() or token-pasting support (literal.h, scoped-cleanup.h,
attributes.h, asan.h, common.h, bytes.h) stay global.  Symbols change
only by common:: and the map's renames, which the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace port \
	"Put the host-dependent code in namespace port; its types in CamelCase" \
	"port/ shares the library's v prefix (vfile_map, vtask_run); the
namespace replaces it (PLAN-cxx-style 2.1).  Symbols change only by
port:: and the map's renames, which the check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace cc \
	"Put the C front end in namespace cc; its types in CamelCase" \
	"The front end's names carried the prefix cc_; the namespace does
that.  Its context, struct cc, becomes cc::Context, so the type no
longer has the namespace's name (PLAN-cxx-style 2.1).  Types in
CamelCase.  Symbols change only by cc:: and the map's renames, which the
check verifies." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step namespace codegen \
	"Put the code generator in namespace codegen; its types in CamelCase" \
	"The code generator and the arm64 and x86-64 backends compiled with it
move from the prefix codegen_ to a namespace, types in CamelCase
(PLAN-cxx-style 2.1).  The walker (codegen/walk/) stays global for now:
it is compiled twice under #define-built names, which a namespace cannot
follow yet.  Symbols change only by codegen:: and the map's renames." \
	"custom-module-namespace-function,custom-module-namespace-type,readability-identifier-naming"

step script defines.py \
	"Use constexpr constants instead of #define for literal values" \
	"A #define has no type or scope and the compiler and debugger never see
its name (PLAN-cxx-style 2.4, Core Guidelines ES.31).  An object-like
macro whose value is an expression of literals becomes constexpr auto,
so it keeps the literal's type; only where the preprocessor does not
read the name (#if, ##, #), no assembly or C file names it, and it is not
in the twice-compiled walker." \
	"cppcoreguidelines-macro-usage"

# if/else changes the compiler's inlining, so no symbol comparison; the outputs
# still must be identical
NOSYM=1 step rewrite conditional-to-if \
	"Replace the conditional operator with if/else" \
	"The style has no conditional operator (PLAN-cxx-style 2.3): nested
ones are hard to read and both branches are converted to a common type
silently.  In a return, an assignment or a local's initializer it
becomes if/else (a chain becomes else if); elsewhere in a statement its
value goes into a local set by if/else just before the statement, when
moving it changes nothing that is evaluated (no side effects in it, or
none in the rest of the statement).  A statement under an unbraced if or
case gets braces.  What is left is listed with its reason: macros, loop
conditions, operands of && and ||, else-if conditions, class types.
Last, so that its copies of the operands carry the earlier rewrites." \
	"custom-no-conditional-operator"
echo "migrate: all $n steps done"
