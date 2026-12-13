# vref

Build with `cmake --build --preset vref`. Run `build/linux/src/vref` on Linux
or `build/src/vref` on macOS. Run from the project's compilation directory.
Pass the source file and a one-based line and **byte** column. Pass the
frontend's language, target, include, and macro options after `--`.

    vref refs example.cpp 12:9 -- -std=c++20 -Iinclude
    vref rename example.cpp 12:9 count -- -std=c++20 -Iinclude
    vref swap-param example.c 7:12 1 2 -- -DDEBUG
    vref extract example.c 8:5 10:18 update_count

`refs` prints locations including the declaration. Editing commands print
a unified diff on stdout after checking the proposed source. From a project
directory, redirect that output to a patch and review it with `git apply --stat`
or apply it with `git apply`. A refusal exits nonzero with a reason on stderr.

| Command after the file and position are supplied | Supported selection |
| --- | --- |
| `refs`, `rename … NEW` | A local variable or named function parameter selected at its declaration or use. Rename requires a fresh identifier in this file. |
| `change-type … TYPE` | One standalone scalar local declaration. |
| `delete-var` | An unused, uninitialized scalar local. |
| `move-up`, `move-down` | Exchange two adjacent, uninitialized scalar local declarations. |
| `add-param … TYPE NAME ARG` | Append a parameter and a decimal integer argument at each direct call. |
| `remove-param … N` | Remove an unused parameter and its decimal literal arguments. |
| `swap-param … N M` | Exchange two parameters and their corresponding arguments. |
| `change-param-type … N TYPE` | Change a parameter's scalar type. |
| `extract … END_LINE:END_COLUMN NAME` | Extract complete arithmetic expression statements inside a simple static function. Select from the first token through the last semicolon. The helper takes the addresses of the ordinary `int` locals and parameters used in the selection. |

Signature commands select a static free function at its definition or a call.
The first version handles one definition, named parameters, direct calls with
single-token arguments, and one translation unit. Indices start at one.
The scalar type spellings are `char`, `short`, `int`, `unsigned`, `long`,
`float`, and `double`. The tool declines unsupported declarations, ambiguous
occurrences, and edits inside macro expansions. C++ coverage follows vcc's
C++ frontend. Cross-file changes and overload-set editing are outside this version.

## Extending the tool

The query build compiles the same frontend sources with `VCC_REFACTOR`
in a separate object directory. The preprocessor supplies physical spelling
ranges and macro invocations. Each language reports declaration and use
bindings while parsing. The C++ hooks ignore tentative lookup. All positions
in the protocol are offsets into the physical main file.

Add shared operations in `src/bin/vref/vref.py`. A command plans a list of
half-open byte ranges and replacements. The shared code checks for overlap,
applies them in memory, reparses an overlay under the original file name and
compiler options, and verifies retained bindings before emitting the patch.
Extend frontend hooks when an operation needs semantic information that the
query stream does not yet contain. Run `python3 bench/vref-test.py` to check
both languages, including applying, compiling and executing the resulting edits.

## Storage migrations with recipes

`vref recipe FILE RECIPE.toml -- FLAGS` plans several edits against the same
source snapshot and validates the complete result in one frontend invocation
after the initial query. This lets a declaration, its writers and its consumers
change together. Recipe parsing uses Python 3.11 or later.

A recipe selects one function with `within`, a sequence of physical lexer
tokens ending in the opening brace. Write one token per space in match
patterns. An `@name` matches a declaration or use with the frontend binding
of that unique local or parameter in the selected scope. Other tokens match
their spelling. Each rule requests `replace`, `before`, or `after`, and an
exact match count (one by default). Use `scope = "file"` for an include or a
declaration outside the function. A replacement containing newlines inherits
the matched line's indentation. Recipes can supply complete macro invocations
as source. Edits cutting through an expansion or discarding a comment fail.

The optional `[storage]` operation describes parallel arrays by their local
names, element types, record fields, and existing output destinations. From
that table vref derives the patterns for the doubling/realloc blocks, guarded
memcpy sequence, and frees. It removes those growth and release sites and
generates a loop that copies record fields to the existing outputs. The recipe
supplies the new allocation policy, record declaration and append expressions.
Other allocation idioms need their own rules. See
[pair-columns.toml](../src/test/vref/pair-columns.toml) for a two-column example.

### Replay of the C++ parameter-list migration

Use the vref binary and [parameter-list recipe](../src/test/vref/parameter-list.toml)
from the tool checkout. Run from a separate checkout of `2df8ed5a`. On the
x86-64 Linux development host the implementation parses in its C bootstrap
dialect with these flags:

```sh
VREF_TREE=/path/to/vref-checkout
file=src/frontend/cxx/declaration/declarator.cpp
"$VREF_TREE/build/linux/src/vref" recipe "$file" \
    "$VREF_TREE/src/test/vref/parameter-list.toml" -- \
    -x c -std=gnu11 -Isrc/include --target=x86_64-linux-gnu \
    -isystem /usr/lib/llvm-23/lib/clang/23/include \
    -isystem /usr/include/x86_64-linux-gnu -isystem /usr/include > migration.patch &&
git apply migration.patch &&
test "$(git hash-object "$file")" = c73d49c71519ca57f515d558c17344709b46ecee
```

The expected blob is the reviewed parser implementation in PR #297. The
recipe runs from the original source and compiler flags alone. The regression
test and benchmark notes in that PR are separate from the storage edit.

### Extract a guarded block

An `[outline_if]` recipe keeps an `if` condition at its call site and moves
the selected compound statement into a file-local void helper immediately
before the enclosing function. Give it one `match` ending in the opening
brace, the helper `name`, and the enclosing pointer `parameters` to pass.
The helper's parameter declarations come from the original source. vref
compares the moved tokens and their recorded name bindings after reparsing,
including the bindings of arguments at the new call.

Use this standalone operation for multiline blocks in file-scope functions
whose inputs are simple named pointer parameters. It supports member access
and, in C, forwarding the pointer as an ordinary argument. Control transfers,
macro expansions and uses of additional enclosing locals are declined. The
[scope-growth recipe](../src/test/vref/scope-growth.toml) extracts the rehash
loop from `cxx_declare`. Run it with the same bootstrap flags as the storage
migration, selecting `src/frontend/cxx/names.cpp`.

For an `int` C function, `return_status = true` replaces the selected branch
with `return helper(...);`. The guard must test a single variable and the
block must end in an unconditional return of a decimal status. Parameters
may be freshly initialized local integers or pointers read by the branch.
The [vasm recipe](../src/test/vref/vasm-benchmark.toml) operates on the
prepared benchmark block in the first commit of the migration.

## Renaming a C++ entity across files (`rename-symbol`)

    cmake --build --preset vcc --target compile-commands   # build/linux/src/compile_commands.json
    build/linux/src/vref rename-symbol FILE LINE:BYTE_COLUMN NEW [--commands F] [-j N] [--part-bytes N] > rename.patch
    git apply --stat rename.patch && git apply rename.patch

`compile-commands` writes each compile command of the `vcc` target, unity
TUs included, from CMake's database (`--no-unity compile-commands` file by
file, for editors; another
project's compile_commands.json works as well).  `vref rename-symbol` is
`vpp --rename-symbol` (`src/bin/vpp/rename-symbol.cpp`), which does it all
in one process on the shared thread pool:

1. Each translation unit runs through `driver_job_run` with
   `-fsyntax-only -fcxx-dump=bindings -fcxx-dump-names=OLD,NEW` (only the
   tokens spelled with either name are written).  A translation unit whose
   dependency file (`-MF`, from the last build) lists no file holding the
   old name is left out; one without a dependency file runs.  A unity TU
   (only `#define` and `#include` lines) runs as parts of about 1 MiB of
   included source each, virtual files the front end reads through
   `cplusplus_source_overlay_set`, so that the C++ front end's unity TU is
   not the whole pass's wall time (`--part-bytes N`, 0 for no parts).
2. The selected token's entity is renamed at every token bound to it in any
   translation unit, a header's once.  Refused: a macro expansion names the
   entity, a token is bound to another entity too, another spelling names
   it, a token spelled with the old name is bound in no translation unit (a
   template none instantiates, a construct the front end does not bind yet:
   see below).
3. The translation units that read an edited file run again, reading the
   edited text through the overlay (the front end keeps no file across
   translation units): each must compile, and its lines must be its first
   pass's with the offsets moved and the renamed tokens spelled anew.
4. One unified diff of the edited files, paths relative to the current
   directory.  Comments and string literals are left as they are.

On vcc's own sources, `owned_array` -> `heap_vector` renames 1693
occurrences in 135 files and `checked_span` -> `view_span` 118 in 47; vcc
builds and passes `make cplusplus-check` after either.  The rename of
`owned_array` reads 21 of the 70 translation units (75 jobs with the
parts) and checks 25 again: 2.0 s of wall time and 10.2 s of CPU on 16
threads with the machine at a load of 21 (2.6 s at a load of 40) (the first, Python, version: 8.3 s and about 45 s of CPU, every
translation unit twice through a 364 MB text dump and a copy of the tree).
Parts of 2 MiB took 3.2 s, of 512 KiB 3.3 s, of 128 KiB 5.2 s (each part
reads its headers again), no parts 4.9 s.  `bench/vref-test.py` renames a
class template shared by two translation units, builds and runs the result,
and checks two refusals (a macro use, a name that is another entity's) and
the rename of a
use in a template nothing instantiates.

### Every type to CamelCase (`rename-symbol --types`)

    build/linux/src/vref rename-symbol --types --under src [--commands F] [-isystem DIR]... [--no-verify] [-j N] > types.patch
    build/linux/src/vref rename-symbol --list-types --under src ...   # FILE:LINE:COLUMN, kind, name per type

One pass for all types: each struct, class, union, enum, alias, typedef and
class or alias template whose name is snake_case and is declared under
`--under` (default: the current directory) becomes CamelCase, the underscores
dropped.  The translation units run with `-fcxx-dump-names=@types` (only
tokens bound to a type, and unbound or macro-made tokens spelled like one),
the first pass names the entities (a declaration that is its own key), the
edits of all of them are planned together, and one second pass checks every
translation unit that reads an edited file.  Vcc's own sources: 4.9 s at -j 8,
about 600 of 650 types over the runs (a second run renames what the first
made possible); `--no-verify` skips the second pass, for debugging the tool.

A token a macro made is edited where its characters are (the macro's body, or
the argument at the invocation) when every expansion agrees on the entity.  An
entity stays as it is, listed on stderr with the reason, when: a token made by
`##` or `#` names it; a macro leaves a token of its name unbound; its name is
bound to another entity too; another spelling names it; a token spelled like
it is bound to nothing (the front end binds no data members, no parameters of
a declaration without a body and no names after `.` and `->`, so a member
spelled like a type blocks it); its new name is spelled by another type; a
macro is named like it (`u128`).  The front end now binds fields,
parameters, names after `.`/`->`, elaborated type specifiers and the names
of a typedef that repeats its struct's tag; the front end
analyses a template nobody instantiates and the bodies nobody calls when it
keeps instantiation uses (`analyse_all_templates`: each template is
instantiated with its own parameters as arguments, diagnostics suppressed,
libraries' templates skipped; a normal compile does none of it).  Two types
are left alone on vcc's own sources: `iterator_concept` and `difference_type`,
members libc++ looks up by name (a rename would break its concepts, and no
rename edits a library).  The other members of that list are bound now:
the members of an explicit or partial specialization of a class (defined with
the specialization's own arguments), the member classes of every
specialization (defined where a use needs them complete, so all of them), and
`typename X<T>::name`, whose `name` is looked up in X's specialization with
X's own parameters (what clang's tools do with a dependent template-id).  A
name a macro also had (`u128`, `i128`) is a type of its own now: softfloat.h's
macros are gone.  `--list-types` prints every type
(class, union, enum, typedef, template) as `FILE:LINE:COLUMN kind name` for a
script, which renames one with `rename-symbol FILE LINE:COLUMN NEW`.  The
bindings the tool needs are recorded only for `-fcxx-dump=bindings`: a
normal compile pays nothing for them.
`-isystem` is given to every job: vpp does not know the host's library
directories.

## C++ bindings (`-fcxx-dump=bindings`)

The C++ front end reports bindings through a developer output instead of
the query build's hooks: `vpp -x c++ -fsyntax-only -fcxx-dump=bindings FILE
FLAGS` writes a line per identifier token of the translation unit, the
included files' too:

    FILE <tab> OFFSET <tab> SPELLING <tab> ROLE <tab> KIND <tab> KEY

FILE is the physical file as the front end opened it and OFFSET the byte
offset of the token in it.  ROLE is `use` (a name lookup resolved it),
`declaration` (it is the name a declaration declares), `expanded` (a macro
made it: written at the invocation, not editable) or `unbound`.  KEY is
FILE:OFFSET of the entity's first declared name, a specialization taken as
its template, so that every translation unit gives one entity the same key;
`-` for an entity without one.  A token with several keys gets a line per
key, which a rename must refuse.  The uses an instantiation makes of its
template's tokens are kept for this output only
(`semantic_analysis::instantiation_uses`).

What is bound today: names of classes, class templates, alias templates,
typedefs, namespaces in a nested-name-specifier, variables and functions an
id-expression names, template-ids, constructors' and destructors' names in
their class, functional casts.  Not yet: members named after `.` and `->`
and their declarations, parameters and template parameters, a namespace's
own name, a member's name in an out-of-line definition, and the names in a
template no translation unit instantiates.  `vtest suite vref-bindings`
checks `src/test/vref/bindings/` against its snapshots; on vcc's own
sources every occurrence of `owned_array`, `stable_array`, `checked_span`,
`table_index`, `owned_buffer` and `source_position` is bound to one key.

