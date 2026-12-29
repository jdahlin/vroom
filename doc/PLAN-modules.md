# C++20 modules: in v++, then for vcc's own components

Steps MO1-MO9 (2026-12-28); what is done is under Status.  Two goals, in this order:

1. **v++ compiles named modules**: interface units, partitions, implementation units and
   imports, with clang's command line, so that CMake and Ninja build a project with it.
2. **vcc's components are modules**: a row of [PLAN-layering.md](PLAN-layering.md)'s table
   is a named module.  What it does not export cannot be used, and the compiler says so,
   not a check of `#include` lines.

The second needs the first: v++ compiles its own sources, and must go on doing so.

## What there is

Read on main at `a719536b3f`.

| Part | State |
|---|---|
| Phase 4: `import`, `module`, `export` at the start of a line | done (`frontend/pp/cxx-token.cpp`) |
| Grammar of [module] | done (`parser/module/module-unit.cpp`); a header unit's name is an error |
| Rules inside one unit: export, module linkage, attachment, private fragment | done (`sema2/rules/module/`) |
| Code for a module unit | refused, "the code of a module unit" (`sema2/sema2.cpp`): no module names in symbols, no module initializer |
| Import | always "module 'M' not found": no compiled interface is written or read |
| Command line | none of clang's module options; no dependency scanner |
| `vbuild` | no `dyndep`, which CMake's module builds use |
| Layers of vcc | done (LY0-LY8): no cycle between components, checked in CI |

The last row was the hard condition for goal 2, as modules cannot import in a circle.

## The compiled interface

What an import costs, and most of the work, is decided by what the file (`.pcm`, clang's
suffix) holds.  Two parts, made in two steps:

1. **The unit after phase 4**, as text with line markers (what `-E` prints), after the
   module's name and the language it was made with (`frontend/cplusplus/module-file.h`).
   The preprocessor reads it at the import's `;`, expanding no macro in it; its own imports
   are read the same way, each unit once.  An import parses and analyses it into the
   importing unit, with the declarations attached to their module (MO3).
2. **The analysis**: the syntax tree and `sema2`'s tables, read in place of analysing
   again (MO6).

The first part is not thrown away by the second.  A template is instantiated from its
syntax and every place is a token (`model/location.h`), so an analysed interface holds
the tokens and the tree in any case.  With part 1 alone everything about modules can be
written and tested: visibility, reachability, merging, symbols.  An import then costs a
parse and an analysis, which is no slower than the `#include` it replaces.

For part 2 the tables are well placed: they are arrays of records that refer to each
other by typed index (`storage/table.h`, `model/index.h`), not by pointer.  A unit's first import could be mapped as
it is.  Any other has to be appended with each index moved by its table's offset, and with
names, compound types and specializations looked up again, as those are unique in a unit.
That needs one list of the index fields of each record, checked when vcc is
compiled, or a new field is silently left out.  Which interfaces are mapped and which moved, and whether
declarations are read only when looked up (as clang does), is decided on MO5's numbers.

### Sharing without a file

`vbuild` can do without part 2 where it runs the build.  Pull request 1759 (open on
2026-12-28) analyses the headers a group of files shares once and forks a process per file:
Skia's `libskia` took 449 G instructions instead of 1,199 G.  Imports suit it better than headers do: an interface
means the same whatever the importer declared or defined before it, which is most of what that work has
to check for a header.  Ninja, and Windows, which has no fork, would still need part 2.

### The same header in two modules

`<stdint.h>` in the global module fragments of `vir` and of `obj`, and included by the file
that imports both, declares the same entities three times.  [basic.def.odr] allows it, and
an importer must make them one.  This is where the other compilers have had most of their
module bugs, and vcc's own code needs it from its first module.  So it belongs to MO3:
a declaration of the global module that is already there from another unit is matched by
its name, scope and signature, and its second definition is compared by its tokens.  A
difference is an error, as in clang.

## Steps: v++

Each is a pull request or a few, with tests that compile, link and run.  The rules are
written from `[module.*]`; where the standard leaves it open, clang decides.

**MO1. Code for a module unit.**  Symbols with the module's name (the Itanium ABI's
module names, `_ZW1M1fv` for `f` of `M`), for what is attached to a module; module
linkage; the initializer `_ZGIW1M` and its calls for the imports, run once.  Inline functions and
variables attached to a module are emitted as clang does.  Needs no import: a module with only an interface unit, called through its symbols.
*Validate:* symbols equal to clang's, recorded in `cxx-mangle-unit`; objects of v++ and clang linked together.

**MO2. The command line.**  `-x c++-module`, `.cppm`, `--precompile`, `-fmodule-output[=F]`,
`-fmodule-file=M=F`, `-fprebuilt-module-path=D`; the file with part 1; clang's errors for a missing file, a
wrong option and a damaged file.  The file has a format version, not vcc's build: it holds
source text, which any vcc reads the same.  Clang's `.pcm` files are not read.
*Validate:* `src/test/diag` for the errors; damaged files fail cleanly.

**MO3. Import.**  Of a primary interface, by any unit and by the module's own
implementation units; `export import`; visibility ([basic.lookup], with argument-dependent lookup),
reachability ([module.reach], [module.context]) and the merging above.  Templates of a module instantiated in the importer.
*Validate:* the standard's examples of [module], now left out as they are several files
(`cxx-spec`); a new vtest suite of programs in several files; clang's `test/CXX/module` and `test/Modules/*.cppm`.

**MO4. Partitions and the private fragment**, interface and internal partitions with their
visibility.  An internal partition is what replaces a component's `x-internal.h`.
*Validate:* as MO3.

**MO5. Builds.**  A dependency scan of phase 4 alone, written as P1689, behind the
command line of `clang-scan-deps` that CMake runs
(`CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS` names the program); `dyndep` in `vbuild`.
*Validate:* a CMake project with `FILE_SET CXX_MODULES` built by Ninja and by `vbuild`, clean and after an edit;
then a real project with modules from `packages/`.  Measured: instructions of an import against the `#include` it replaces.

**MO6. No analysis at an import.**  First in `vbuild`, by forking after the imports a group
of files shares, on top of pull request 1759.  Part 2 of the file only if the
numbers of a build with Ninja ask for it.  *Validate part 2:* the same
diagnostics and objects, byte for byte, with part 1 alone and with both, over all module
tests; the gate is a unit importing a large module and using one name, in instructions, against clang's.

Later, not needed for goal 2: `import std` (the libraries' own `std` interface units, a good
test of MO3 and MO6) and header units (`import <vector>;`), which bring macros with them.

## Steps: vcc's own sources

**MO7. One component, `vir`.**  It uses only `common`, `port` and the facts, and its
internals are apart already.
- `src/vir/vir.cppm` exports what `src/include/vir/` declares: it includes those headers in an
  `export extern "C++" { }`.  The entities stay in the global module, so files that
  still include the headers go on working and symbols do not change, and no second list of names
  is needed, as `export using` would.  A file with both has its includes before the import.
- Its users import `vir`, one component at a time.
- Macros are not exported: `src/include/vir/` has 33 `#define`s, include guards counted out.
  Constants become `constexpr`; a macro that has to be one stays in a small header.
  `VBUG` needs none of its own: `std::source_location` gives the place.
*Validate:* every host compiler builds it; measured before and after: a build from
scratch, a build after an edit of `vir`'s interface and of its internals, and the speed of `v++`.

**MO8. Decide on the numbers.**  Go on if a build from scratch is at most 10 % slower,
a build after an edit of internals is no slower, and `v++` is as fast.
What to expect is not known: PLAN-layering.md measured a header unit equal to the
precompiled header, and named modules were not measured.  Against them: an interface is compiled
before its users, so the build is less parallel.

**MO9. The other components**, from the bottom of the layers up: `common`, `port`, `lex`, `obj`,
`diag`, `pp`, `as`, `ld`, `codegen`, the front ends, `driver`.  In each, declarations move
from the header into the interface unit and become the module's own; `x-internal.h` becomes an internal partition, and
`VPRIV`, which expands to nothing (on about 2,700 lines), goes.  `vtest --check layering` then reads
`import` lines, for the direction; its rule `internal` is the compiler's.

## What stands in the way of MO7

The compilers that build vcc must all take named modules:

| Host | Today | With modules |
|---|---|---|
| clang 23 (Linux, Homebrew on macOS) | main compiler | works |
| v++ itself | CI | works; it is its own scanner |
| GCC 15 | not in CI | works: builds v++ and vtest, which pass the suites at -O0 to -O3 |
| GCC 14 | CI (`debian13-gcc14`, which only builds) | does not: see "GCC 14" below |
| MSVC | cl on Windows | has them; to be tried in MO7 |
| Apple's clang | was preset `vcc-apple-clang` | CMake does not support modules with it: removed (MD1) |

CMake goes from 3.25 to 3.28 at least, for `FILE_SET CXX_MODULES`.

## Decisions for the owner

- **MD1. Apple's clang as a host.**  Recommended: drop the preset at MO7; Homebrew's clang builds vcc
  on macOS.  The alternative, headers kept beside every module, is two
  descriptions of each interface for good.
- **MD2. Order.**  Recommended: MO1-MO5, then MO7 and MO6 side by side.
  The pilot could start today with clang as the only compiler,
  but v++ would stop compiling itself until MO5.
- **MD3. Named modules, not header units**, for vcc's components.  Recommended: named.
  Header units hide nothing, which is what goal 2 is for.

## Status

2026-12-28, on `cxx/module-units`:

- MO1: done.  Symbols as clang's (`vtest cxx-mangle-unit -k module`).
- MO2: done.  A module file is a compile's input too (`-c M.pcm`), analysed by the standard it was written with
  (`vtest vbuild-modules`); damaged ones, a unit that imports itself and import cycles: `vtest cxx-modules-refused`.
  A `.cppm` without a
  module-declaration is an error only where its module file is written.
- MO3: done: `vtest cxx-modules` (programs) and `cxx-modules-refused` (what an import does not
  make visible: errors on the lines where clang has them).  A module and its importer may
  include the same standard headers.  Pull request 1759 changes the same parts of the front
  end, so MO3 lands after it.
- MO4: interface and internal partitions done (the test `partitions`), the private fragment
  parsed and analysed.
- MO5: done.  The real project is {fmt} 12.2.1 (`packages/ports/fmt-tests`): its module `fmt`, twenty of the library's
  headers in the global module fragment, by `FILE_SET CXX_MODULES`; its 22 test programs, `module-test` among them, pass,
  built by Ninja and by `vbuild`.  vcpkg's toolchain file names v++ as the scanner.  The scan is
  `v++ -format=p1689 -- COMPILER ARGUMENTS` (`driver/module-scan.cpp`): the same bytes as
  `clang-scan-deps`'s on the test modules.  A CMake project with a `FILE_SET CXX_MODULES`
  builds with v++ alone, by Ninja and by `vbuild` (`dyndep`): clean, after an edit of an
  implementation and of an interface, with an interface that does not compile, and after the
  imports changed.  `vtest vbuild-modules` tests `dyndep` without CMake.
- MO6: needed.  A module with `<algorithm>`, `<map>`, `<string>` and `<vector>` in its global
  module fragment and an importer that calls one function of it (user-mode instructions):

  | | `#include` of the four | `import` |
  |---|---:|---:|
  | v++ | 1.05 G | 1.17 G |
  | clang 23 | 1.65 G | 0.12 G |

  An import analyses all of the module's text again, so it costs what the headers do.
  {fmt}'s module, and a program with one `fmt::print` (instructions, `-O2`):

  | | the module | `import fmt;` | `fmt/format.h` | all that the module exports, included |
  |---|---:|---:|---:|---:|
  | v++ | 8.12 G | 6.29 G | 1.39 G | 5.44 G |
  | clang 23 | 21.19 G | 0.17 G | 2.11 G | 9.72 G |

  So with Ninja a file is dearer by the import than by the one header it needs, and still is after the step below.

  Part 2, first step: done.  A function of an imported unit, no template's, has its body
  analysed when something here needs it, as a template's was already
  (`FunctionDefinitionRules::waits_for_importer`, `Context::WaitingBody`): a use that is evaluated, a
  constant evaluation, an object of a class with it as a virtual function or destructor.  What only the
  unused bodies would instantiate is not instantiated.  The unit's own compile has reported the errors in them.
  The digests that match a declaration of two global module fragments are made only of
  a file that a second unit comes to.  `vbuild` analyses the imports it shares whole, or each file would analyse
  the same bodies again (15.9 G for the eight files below, and not 14.4 G).

  | `-O2` | before | now |
  |---|---:|---:|
  | `import fmt;` and nothing more | 6.29 G | 3.43 G |
  | `import fmt;` and one `fmt::print` | | 3.99 G |
  | {fmt}'s module and eight importers, Ninja | 58.3 G | 39.9 G |
  | the same, `vbuild` | 14.5 G | 14.4 G |

  A declaration's file is found by skip links between the line markers of a module's text, not from the last one
  back (2026-12-29): `import fmt;` 3.13 G, with one `fmt::print` 3.69 G; of vcc's own files, compiled alone, a small one
  10.8 to 8.8 G and a larger one 16.2 to 13.4 G.  In the small one the parse is 54 % now, that of function
  bodies alone 20 %, and the analysis of the imported units 10 %: not to parse an unused body is worth
  more than the analysis's tables, which without the tokens and the tree save little.

  The self-build after it (`v++ vlink vtest`, `-j 6`): 1,620-1,640 G instructions with what `vbuild` shares
  (1,920 before), 5,361 G with `--no-share-headers`, each compile on its own as under Ninja (6,087 before;
  1,885 before there were modules).  Not parsing unused bodies can take 7 to 11 % at most of a
  compile away (`import fmt;` and two of vcc's files; their tokens are read in any case, to find a body's end), and
  needs the parser during the analysis: not worth it.  Only the analysis in the `.pcm` file would bring a build by Ninja near `vbuild`'s.

  Part 2 of the file, looked at on 2026-12-29 and not begun: the analysis's state is about 220 arrays and hash
  tables under `sema2/{storage,model,context}` (counted by grep) and the front end has some 90 mentions of `thread_local`, so
  saving it is a project of its own.  `vbuild` takes Ninja's command line and `build.ninja`
  ([PLAN-build.md](PLAN-build.md)) and pays none of this.  Recommended, for the owner to decide: do it
  only if v++ is to be fast under Ninja itself or make.

  Objects are byte for byte those with every body analysed (`-fcheck-uninstantiated-templates`)
  for `cxx-modules` and {fmt}'s module test, whose 37 tests pass at each level.

  In `vbuild`: done.  Files that begin with the same imports and are compiled with the same
  options share one analysis of them (`bin/vbuild/share-imports.cpp`): a compile server forks
  a child per file after the imports.  Twelve such files and the module above, all
  compiled, `--verify-shared` finding every object that of the file alone:

  | | instructions |
  |---|---:|
  | twelve files with `#include` | 12.6 G |
  | module and twelve imports, `--no-share-headers` | 15.2 G |
  | module and twelve imports, shared | 2.4 G |

  Without `dyndep` too, where the command names the module files.  {fmt}'s module and eight files that import it:
  39.9 G by Ninja, 14.4 G by `vbuild`.

  Files with directives before their imports share them too, which is every module unit with a global
  module fragment (2026-12-29).  The group's server reads the module- and import-declarations its files
  have in common and analyses the units these import, which nothing sees yet (`Analysis::units_ahead`); a child reads
  its file from the first line, and the file's own import finds its unit analysed.  A group is of the files
  with the most imports in common, four or more, then of those with fewer.  The server's command names the module
  files of all its compiles.  A depfile has the module files last, so that it does not tell who read them first.
  vcc built by v++ and `vbuild --share-headers` (`v++`, `vlink` and `vtest`, from nothing, `-j 6`):

  | | before modules (`9ef466dad0`) | components as modules | ... and shared |
  |---|---:|---:|---:|
  | instructions | 1,885 G | 6,087 G | 1,920 G |
  | time | 99 s | 339 s | 109 s |
  | compiles that shared headers or imports | 947 of 1,210 | 262 of 1,252 | 1,121 of 1,252 |

  `--verify-shared` finds each of the 1,120 objects and depfiles that of the file compiled alone.
  With clang modules cost vcc nearly nothing (MO8), so MO8's gate had not shown the second column; a
  build of vcc by v++ and Ninja still costs that.

  Not shared: files compiled with `-g`, and imports after an `#if` that is open or after a declaration.
  Part 2, what is left: the owner chose on 2026-12-28 to go on with it.  Of the 3.4 G, parsing is about 40 %
  (tokens 15 %, function bodies 16 %) and the analysis of declarations and classes most of the rest.  Ways on,
  the first without a new file format:
  - An imported body is not parsed before it is needed either: at most the 16 %.  The parser then needs its
    scopes and names back as they were at the body.
  - The file holds tokens, not text: at most the 15 %.
  - The file holds the analysis's tables, moved into the importer's.  Only this can come near clang's 0.17 G.  It is 38
    tables and some 30 hash tables, with each index moved and what two global module fragments have in common made one.
  - An image of memory, mapped at a fixed address, works only for an import that comes first in a file, which
    vcc's own files and {fmt}'s test do not have; vcc had one for headers and removed it (`51ce66b67a`).  Not taken;
    [RESEARCH-header-sharing.md](RESEARCH-header-sharing.md), option F, advises against it too.
  - Leaving out what the module does not use of its global module fragment ([module.global.frag]/3) saves
    little: by name it keeps 75 % of {fmt}'s tokens, and clang's reduced file is 16 % smaller.  Not taken.
- vcc builds itself with v++, its components modules, and the result passes `vcc`, `diag`, `cxx-run -O 0`,
  `cxx-modules` and `cxx-modules-refused` (2026-12-29; CI's job `self-host`).  What that needed is in the test
  `cxx-modules/language-linkage`.
- MO7: done, but for MSVC, macOS and musl, which CI tries.  `vir` is a module (`vcc_cxx_module` in
  `cmake/functions.cmake`), imported by `virtest`, `viralloc`, `vtest`'s suites of vir, `codegen/gen.h` and so by
  `sema2/lower` and the Rust front end.  Its macros are constants and functions of namespace `vir`, but for the
  opcode table's own `VIR_OPCODE_ROW`.  Built with clang 23 and GCC 14.  What was learnt:
  - An `#include` of the same header after the import is an error in clang and GCC; before it, fine.  GCC
    refuses also what the module's own includes define.  A header that others may follow
    therefore has `vir/module.h`: the import for clang and v++, the headers for GCC and MSVC.
  - CMake does not scan precompiled headers, so none has an import: the code generator's
    internal headers go on including vir.  An import in one would also not be seen by the
    files compiled with it (clang 23).
  - ccache does not hash module files, and a changed interface was a hit: importers name the file in
    `CCACHE_EXTRAFILES`.
- MO8: go on.  `v++`, `vtest`, `virtest` and `viralloc`, one core, no ccache, clang 23 (user-mode instructions):

  | | before | `vir` a module |
  |---|---:|---:|
  | from scratch | 4,081 G, 485 s | 4,107 G, 489 s |
  | after an edit in `vir/alias.cpp` | 4.3 G | 4.4 G |
  | after an edit in `vir.h` | 1,016 G, 118 s | 982 G, 115 s |

  No gain in build time to speak of; the reason for MO9 is what a module hides.
- MO9: `diag` and `obj` are done, the pattern for the others:
  - `DIR/NAME.cppm` exports the public header, which stays for what is not converted; `DIR/internal.cppm`, the
    partition `NAME:internal`, replaces `NAME-internal.h`, and `VPRIV` goes.
  - The partition includes vcc's headers that the files share in its purview, in `extern "C++"`: an importer sees their
    names.  Macros do not come along: a file includes what defines those it uses.
  - The standard library's headers go in global module fragments only ([using.headers]/3; GCC 14 refuses `<atomic>`
    elsewhere): in each file those it uses, in the partition those that vcc's headers include.
  - Functions in shared headers are `inline`, not `static inline`, which a module may not expose.
  - GCC 14 fails internally on glibc's `_FORTIFY_SOURCE` functions out of a module: off for these files.
  - Cost of `diag`'s 15 files, clang 23, one core: 15.3 G instructions with the precompiled header, 20.1 G as a module
    (29.8 G with the shared headers included by each file); after an edit of one file 0.5 G and 0.6 G.
  - A constant of a shared header is `inline constexpr`, one of a file `static constexpr`.
  - MSVC 19.52 (`cl` under Wine, the flags of `cmake/flags.cmake`) compiles `vir`, `diag`, `obj` and what
    imports them.
  - `common` and `port` stay headers (measured 2026-12-28).  All of both cost a file 0.03 s, on top of 0.12 s for the
    system headers they read; most `.cpp` files want their macros (`literal.h`, `fail.h`, `attributes.h`), which no
    module exports; and neither has an internal header to hide.  Against it: `suite-host-dispatch`, `task-test`,
    `lextest` and the fuzzers compile their files one by one with flags of their own, and would each need module files.
  - `vtest --check layering` reads `import NAME;` and `.cppm` files.
  - Windows: nothing may come before `module;`, so a module unit has no forced `host/posix.h` (only `cl` allows one);
    `port`'s Windows headers include what they use (`common` may not include it: it has `<windows.h>`).
- `as` done: `as:internal`, and `as:x64` for what the x86-64 instruction families share (`x64as.h` before).
- `pp` done: 27 files, `pp:internal`; what were its macros are functions and a range
  (a partition exports none).  An inline function of a partition may read an `extern thread_local` only if that is `constinit`: GCC 14 crashes on it
  otherwise.
- `cc`, the C front end, done: 69 files, `cc:internal`; about 2,400 uses of macros became functions.  The tables stay
  textual headers.  The precompiled header had hidden clang's warnings about its text; a partition does not.
- `rust`, the Rust front end, done: 112 files, partitions `:internal` (syntax, macros, the parser), `:check` (types to
  lifetimes) and `:lower`; the headers stay text.  14 files, every eighth, one core: 3.56 s of CPU before, 1.79 s now.
  GCC 14 also fails on a class that one partition declares, another defines and a table's `std::to_array` copies: define
  it where it is declared.  Two pairs of different types had one name (`Form`, `LiteralForm`), which the import showed.
- `cplusplus`, the C++ front end, done: 386 files, sixteen partitions.  `:internal` is what the lexer and the parser
  share; each layer of `sema2/` is one (`:syntax`, `:model`, `:context`, `:rules_CLAUSE`, `:lower`, `:sema2`), a
  `.cppm` that includes the directory's headers.  Those headers include only their own partition's.
  - `:model` is `model/` and `storage/` together: the handles' inline functions are defined in `storage/`.
  - 45 files, every eighth, one core, clang 23: 29.0 s of CPU before (precompiled header), 10.7 s as a module (272 G
    and 91 G instructions).  The seventeen interface units take 5 s; an edit of a header of `model/` rebuilds all of `sema2/`.
  - GCC 14 finds a using-declaration twice that two units have (an alias or a definition instead); it fails internally on a
    call through a member pointer that is a template argument (through a variable instead), on a member initialized by
    default whose type another unit has the constructor of (`{}`), and on a `static` function whose address an
    inline function keeps (a static member instead).
  - `cl` does not see such a using-declaration at all, takes a class that one unit declares and another defines for
    incomplete, and reads a class's friends with it: `Handle` befriends none that holds a handle.
- `codegen` done: 131 files of three architectures, seven partitions (`:internal`, `:walk`, `:builder`, `:x64`,
  `:a64_lowering`, `:x64_lowering`, `:wasm_lowering`).  About 1,900 uses of macros became functions and constants first.
  `gen.h` reads `vir` in the partition, once.  GCC 14 takes a structure that one partition declares and another
  defines for incomplete: `-fno-module-lazy` (GCC 15 has no such fault).
- `driver` done: 23 files, `driver:internal`; the generated tables stay textual headers of the one file that reads each.
- `ld` done: 63 files, `ld:internal`; `dso.h`, `dyn.h` and `dyn-api.h`, which only the internal header read, are in it.
  A template in a shared header does not destructure a `std::pair` (`cl` looks for `std::get` where it is instantiated).
- The Microsoft ABI: a module unit's code is generated since MO9.  As with clang, a module's names have no suffix (`cl`
  appends `::<!NAME>`), so a name of module linkage clashes with another unit's of that name (the test `templates` does
  not link there, with clang either); each unit registers its own initialization in `.CRT$XCU` and no importer calls it.
  Six of the seven tests of `cxx-modules`, linked by `link.exe`, run under Wine.  All of v++ (958 objects, before
  `driver` was a module) compiles for it, links with `link.exe` and gives the same objects as v++ on Linux for 23 files
  of those tests.
- GCC 14 (14.3) cannot build vcc's modules.  GCC 15.2 has none of these faults:
  - A defaulted function of a class that one partition completes and another uses first is not generated (the link fails).
  - A class that one partition names and another completes keeps alignment 1 for who imports both:
    `Optional<uint64_t>` in `ConversionSequence` is at 42 in one file and at 48 in another.  Nothing is reported; with the
    first fault worked round, v++ links and crashes on `<utility>`.
  - It fails internally on that case reduced to three files of twenty lines, and refuses to read some of the partitions it wrote.
  - GCC 15 too loses the object of a `std::source_location::current()` that an imported function has as its default
    argument: the preprocessor's callers pass `__LINE__`.
- Not of modules: GCC 14 and 15 leave two members out of `UnresolvedNameNode`'s designated initializer (main as well);
  they are assigned in the constructor.
- CMake 4.5 gives every target that scans for modules an `import std` target, which `cl` fails on: `src/CMakeLists.txt`
  empties `CMAKE_CXX_STDLIB_MODULES_JSON`.
- `cl` lays an anonymous union with members of class type out larger when it reads it from a module: such a union has a name.
- The unit tests that include an implementation file (`src/unit-tests.cmake`) are made into units of its module.
