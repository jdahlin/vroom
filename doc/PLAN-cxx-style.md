# Plan: a C++ style for vcc, the rewrites that get the tree there, and the checks that keep it there

Status: decisions taken 2026-11-28 (section 5); C0 done 2026-12-10 (STYLE.md has
the C++ rules).  Since
2026-12-06 `.clang-tidy`'s modernize checks hold too;
where a rule here disagrees with one of them (rule 14's `auto`), the check
wins.  Background and the rule candidates are in
`RESEARCH-cxx-style.md`; the file, name and comment rules today are
`STYLE.md`.  Steps C0-C8 below; update a step's status here.

## 1. Where we are

Measured on main (e8db49341), `src/` without `test/`:

| | |
|---|---|
| Sources | 829 files, about 384,000 lines; all compiled as C++ (gnu++20): `VCC_LANG=c` is gone, so no rewrite has to stay valid C |
| C++ front end (`frontend/cplusplus`) | 236 files, 143,000 lines; `CPLUSPLUS_FLAGS` already: no RTTI, no library headers, no static constructors, `-Werror` |
| Type names | 751 distinct `struct`/`class`/`enum`/`union` names plus 122 typedef names, nearly all `module_noun` in lower case; 7 CamelCase, all in the C++ front end |
| `typedef` | 1,264 |
| Conditional operator | in 428 files outside the C++ front end |
| Token-pasting macros (`##`) | 120 uses: the hazard for any automatic rename |
| Enumerators | about 3,000, `MODULE_NOUN_VALUE` |
| clang-tidy | 23.1.6 on this host with `run-clang-tidy-23` and `clang-apply-replacements-23`; no `.clang-tidy` in the tree |

Pilot, `ld/symbol-table-write.cpp`: `google-readability-casting` and
`modernize-use-nullptr` with `-fix` rewrote 21 lines (`static_cast` where the
conversion is a standard one, `reinterpret_cast` for `char *` to
`elf_symbol *`), and the file compiled unchanged afterwards.  The four
`ld/symbol*.cpp` files report 34-54 casts, 9-16 of them C casts clang-tidy
cannot classify, 12-14 `NULL`/`0` pointers each, and the same 84 naming and
52 typedef findings each: those come from the shared headers, so a rename
is a change to headers first.

## 2. The style

Base: **LLVM's coding standards**, the guide closest to a compiler without
exceptions or RTTI and with its own containers.  From the **C++ Core
Guidelines** only the bounds, type and lifetime profiles, which clang
already checks (`-Wunsafe-buffer-usage`, `-Wlifetime-safety`,
`[[clang::lifetimebound]]`).  MISRA C++:2023 is the model for how a rule is
worded (decidable by a tool, one sentence, an example), not a rule source.

### 2.1 Names

| Kind | Rule | Example |
|---|---|---|
| Namespace | the module, lower case | `ld`, `pp`, `vir`, `cplusplus` |
| Type (class, struct, union, enum, alias, concept) | CamelCase, no module prefix inside the namespace | `ld::Symbol`, `vir::Block`, `pp::Macro` |
| Template parameter | CamelCase | `Element`, `Count` |
| Function | `noun_verb` in lower case, as today, the module prefix replaced by the namespace | `ld::symbol_find`, `vir::block_dominators_build` |
| Member function | `noun_verb` or `verb` | `block.successors_count()` |
| Variable, field, parameter | lower case words (STYLE.md "State") | `stack_offset` |
| Enumerator | `enum class` with CamelCase values | `vir::Op::Add` |
| Constant (`constexpr`) | lower case words, as a variable | `page_size` |
| Macro | `VCC_` or the module upper case; only where a template or `constexpr` cannot do it | `VCC_BUG` |

Why this split: CamelCase types tell a type from a value at a glance, which
lower-case `ld_symbol` next to `ld_symbol_find` does not; snake_case
functions keep the noun-before-verb sort order and most of today's call
sites.  LLVM uses CamelCase for both, Google for functions too; Chromium,
Abseil and the standard library's own style differ again.  The point of
the table is one answer per kind, checked by
`readability-identifier-naming`.

The module prefix exists because a unity TU makes every static name visible
to its module; a namespace per module does the same job and gives it to the
compiler.  Moving to namespaces is the step that makes the prefix
redundant, so names change once, not twice.

### 2.1a `struct` or `class`

The two keywords differ only in default access; the choice says what kind
of type it is (Core Guidelines C.2 and C.8, LLVM, Google):

- **`struct`**: a plain record whose members are all public and may each
  take any value independently: a token, a relocation, a symbol table row,
  options.  It may have constructors, comparison and small helpers that
  establish no invariant.  Most of today's types are this, and stay `struct`.
- **`class`**: a type with an invariant between its members (a buffer's
  size never above its capacity, a table's index in step with its
  entries), so the members are `private` and only member functions change
  them: owners, containers, arenas, caches, the contexts that hold state.
- One rule a tool can check: a type with a `private` or `protected`
  member is a `class`; a `class` has at least one; a `struct` has neither
  (`cppcoreguidelines-non-private-member-variables-in-classes` and a
  matcher for the rest).

So no blanket migration from `struct` to `class`: a type becomes a `class`
in the step that gives it private members and the functions that keep its
invariant (C7, `init`/`free` pairs and the `ctx` structs first).

### 2.2 Library

- **No C++ standard library headers** (rule 3, `-nostdinc++`): build time,
  heap calls and bootstrapping.
- **Ours in `common/`**, each with a line in `STYLE.md` saying what it
  replaces: placement `new`, `initializer_list`, `<compare>`'s ordering
  types, the traits in use, a span and a string view, a small vector, an
  owning pointer (`owned.h`).  The C++ front end already compiles libc++;
  each of these is small and tested against the standard's wording.
- **Third-party** code is allowed vendored and pinned if it builds under
  `CPLUSPLUS_FLAGS`, allocates through our allocator or not at all, has a
  compatible licence and does something we would otherwise write.  Today's
  xxh3 and BLAKE3 pass.

### 2.3 Other rules

`RESEARCH-cxx-style.md` sections 5 and 8, with its recommendations taken:
named casts only, and of those `reinterpret_cast` only between integers
and pointers (`uintptr_t`, addresses); a pointer pun is C7's to remove (the
cast rewrite counts them), and no compiler builtin is written in the code
(`__builtin_bit_cast` and the like stay in `common/`, behind a named
function, if one is needed); `static` functions, unnamed namespaces only round types;
distinct index types; `[[nodiscard]]` on what returns failure; no
conditional operator; no `goto`; no exceptions, RTTI, `virtual` or
multiple inheritance until a decision says otherwise; `using` not
`typedef`; `nullptr`.  Findings are errors from the first day, with a
baseline for what exists.

### 2.4 From C to C++

The rules above are spellings; this is the part that changes how code is
written.  Counts are rough (`grep` over `src/` without `test/`, 2026-11-28).

| C idiom | Count | C++ instead | How |
|---|---|---|---|
| `struct X` at every use | 2,667 | `X` | clang-tidy has no check; a Transformer rule, with C6's rename |
| `#define` constants | 290 | `constexpr` variables or `enum class` | Transformer per macro; one whose users paste or `#if` on it stays |
| function-like macros | 643 | inline functions, templates, lambdas | by hand per family, `##` users first; what must stay a macro (`__LINE__`, statements) says why |
| `void *ctx`/`arg`/`data` | 136 | the real type; a template where one function serves several | by hand: the callers show the type (the thread pool's jobs, callbacks) |
| function-pointer tables | 83 pointers | a struct of typed pointers kept, or a template parameter; `virtual` only by decision (section 5) | by hand |
| `memset`/`memcpy` on objects | 376 / 733 | value initialization (`X x{}`), assignment, constructors; `memcpy` stays for bytes and type punning (`bit_cast`) | clang-tidy `bugprone-undefined-memory-manipulation` finds the wrong ones; GDB's deleted-overload trick (`RESEARCH-cxx-style.md` section 2) keeps them out |
| pointer and length | 370 `const char *, size_t` | our span and string view (2.2) | per module, from the leaves (`common/`) up |
| output pointer parameters | many | a returned value or struct; `[[nodiscard]]` | by hand, with decision 3 of RESEARCH section 8 |
| `goto` cleanup | 149 | owners with destructors (`owned.h`), `VAUTOFREE` gone | per function; the C++ front end has none already |
| manual init/free pairs | | constructors and destructors, owners | as above |
| C casts, `NULL`, `typedef`, plain `enum` | | 2.3 | C2, C3 |

Each row is a step of C7 below, landed per module like the others, checked
by `src/scripts/refactor.py check` (byte-identical outputs: none of these may
change what vcc emits).  Performance is the constraint: a C++ form must
compile to the same code or better (`src/scripts/vbench.py gate`), and a hot
path keeps the C form with a comment when it does not.

## 3. Tools

| Job | Tool | Why |
|---|---|---|
| Mechanical rewrites with a fix-it | `run-clang-tidy-23 -fix` + `clang-apply-replacements-23` | casts, `nullptr`, `using`, `override`, renames: done and tested by LLVM; the pilot compiled unchanged |
| Rewrites only we need | Clang Transformer (`RewriteRule`, a small tool in `src/tools/`) | conditional operator to `if`, `malloc`/`free` to `owned.h`, index aliases to types, `module_x` to `module::x` |
| Macros, the 120 `##` | by hand, before the rename | no tool renames inside a pasted name |
| What no rule expresses | an LLM pass, one file per commit, behind the same checks | a struct of function pointers to a class, a macro family to a template |
| Enforcement, now | `.clang-tidy` in the tree, `vtest --check lint` (clang-tidy over the tree, findings against a baseline), in `src/ci-tests.cmake` | needs `clang-tidy-23` in the CI container |
| Enforcement, later | `v++ -x c++ --lint` with fix-its through the diagnostics engine (`vcc --fix`) | as fast as the compile; tests the front end on our sources; clang-tidy stays its reference (RESEARCH section 6.4) |

Coccinelle was considered: good on C, weak on C++, and the tree is C++ now.

**Every rewrite is checked by vcc's output**: a commit that changes no
behaviour must leave `src/scripts/vcc-same.py --base` byte-identical (arm64,
Darwin and x86-64 modes), with `make vcc`, `make cplusplus-check`,
`vcc-ctests.py` and `vcc-diff.py cmp` green.  The perf gate
(`src/scripts/vbench.py gate`) runs on the renames, which touch inlining-sensitive
headers.  A rewrite commit is the tool's output plus the tool's command
line in the message, so it can be redone on a rebased branch instead of
merged.

## 4. Steps

### Status (2026-11-30)

The migrations are a replayable list, `src/tools/refactor/migrate.sh`:
each step is one commit with its reason and its checks, made by
`src/scripts/refactor.py` (rewrite, format, check against HEAD's build,
enforce, commit) or a hand patch in `src/tools/refactor/patches/`.  After a
rebase it is rerun from main, not merged.

Applied to main on 2026-11-30 (replayed on 096b90c3d; what the replay needed: 05 and 90
refreshed for `port/reserve.cpp`, `after-as.diff` and `after-common.diff` for
names the rename misses, conditional-to-if taught range-for bodies, and the
nullptr step keeps out of `frontend/cplusplus`, whose own rule is
`cxx-nullptr.py`).  Earlier, all 25 steps replayed on main (870d45d09): patches 01-06, nullptr,
redundant typedefs, using, named casts, struct spelling, namespaces `ld`,
`driver`, `vccd`, `vir`, `obj`, `lex`, `as`, `pp` (with `diag`),
`utils`, `common`, `port`, `cc`, literal `#define`s to
`constexpr`, conditional operator.  On the
result: the vcc suites at -O1, -O2, -O3, cxx-run, vccd-test, common-test,
fuzz-regress, vas-obj, vlink-opts, vir-test, the file-by-file build,
cplusplus-check and cxx-lint pass; v++'s instruction count over 400 test
files is unchanged at -O0 and -O2.  `src/ci-tests.cmake` on the result
(host, not the containers): generic and x86 pass after the final harness
patch; asan passes except `cxx-run instantiation-depth-1000`, which
unmigrated main refuses the same way under ASan.  Not run: kernel parity and boot, the
CI containers, Windows, arm64 hosts, `vbench.py gate`.

| Plan step | Status |
|---|---|
| struct spelling | enforced by `cxx-lint.py`'s `vcc-struct-spelling` (the rewrite rule's edits as findings; 0 on the migrated tree) |
| C1 check | `.clang-tidy` (11 checks), `vtest --check lint`, `src/scripts/cxx-lint-baseline.json` (7,761 findings) on main; in `cmake --workflow --preset generic` |
| C2 nullptr, named casts | done (what the casts leave: macros, pointer puns, `(void)x`) |
| C3 typedefs / enum class | typedefs done; `enum class` started (vir: Target, Carry, SymbolKind, BarrierKind, X87Op); `cppcoreguidelines-use-enum-class` in the lint: 276 left in 99 files, none may be added |
| C4 conditional operator | done where it cannot reorder evaluation; the rest listed |
| C5/C6 namespaces | `ld`, `driver`, `vccd`, `vir`, `obj`, `lex`, `as`, `pp`+`diag`, `utils`, `common`, `port`, `cc`; codegen and arch next |
| C7 C idioms | started: 144 literal `#define` constants to `constexpr` (`defines.py`) |

Next, with what is known to be in the way:

- codegen and `arch` (tried 2026-11-29: 2,341 names): the walker is
  compiled twice by `#define` (`walk/prefix.h`, `WALK_LOWER`'s `##`), and
  `walk/walk.h` and `proto.h` are included twice without a guard, so a
  namespace around them leaves stray braces and the pasted names
  (`virbuild_`...) unresolved.  It needs a design first: two namespaces
  for the two instantiations, or the walker as a template over its
  lowering.
  Leaving only `codegen/walk/` global was tried too: the walker calls
  the backends (`x64_call`, `virbuild_*`) through its own global
  prototypes, so their definitions cannot move without it.
- `enum class` (C3): 276 enums in 99 files (`vtest --check lint --report`); the lint keeps new ones out.

Bugs in the tools found on this tree, each with what handles it:
modernize-use-using's overlapping edits on `typedef struct X {...} X` and
anonymous structs (`redundant-typedef` first), its lost `const` on function
pointer typedefs (own `typedef-to-using`); clang-tidy exporting a compile
error's typo correction as a fix-it (only the requested checks' fix-its are
kept); a file reached by two spellings of its path edited twice (one edit
per real path and offset); headers named by a relative path skipped by a
`/src/` header filter (every header offered, kept by real path); a
`return c ? a : b` under an unbraced `if` (only returns in a block);
clang-tidy's rename silently renaming names built by `##` (the symbol
check).  Problems on main found on the way: ten files that compiled only
in the unity TU and three unreachable returns (patches 01-03).

Each step lands per module (smallest first: `common/`, `port/`, `utils/`,
`ld/`, ..., `frontend/c/` last), one commit per rule per module, so parallel
branches conflict in one place at a time.  Other work lands on main all the
while; a rewrite branch lives a day, not a week.

- **C0. Decide** (section 5) and write `STYLE.md`'s C++ part from section 2.
- **C1. The check without the fixes.**  `.clang-tidy` with the rules of
  section 2, `vtest --check lint` with a baseline per check and file (a
  count that may only fall; `--bless` rewrites it), in `src/ci-tests.cmake`
  and `.github/ci/setup-debian.sh`.  From here no new finding lands.
- **C2. Casts and null pointers.**  `google-readability-casting`,
  `modernize-use-nullptr` with `-fix`; the C casts it cannot classify by
  hand, most are `void *` to a context and want `static_cast`.
- **C3. `using` and `enum class`.**  `modernize-use-using` with `-fix`;
  enums to `enum class` one at a time (each changes its users' spelling and
  loses implicit conversion to `int`, which is the point).
- **C4. The conditional operator.**  A Transformer rule: `x = c ? a : b`
  and `return c ? a : b` to `if`/`else`; anything else (in a macro, an
  argument, an initializer) listed for hand work.
- **C5. Namespaces.**  One module at a time: wrap in `namespace MODULE`,
  rename `module_x` to `x` inside and `MODULE::x` outside (Transformer:
  declarations and references through the AST, so a comment or string with
  the name is reported, not changed).  Token-pasting macros are rewritten
  first.
- **C6. CamelCase types.**  `readability-identifier-naming` with `-fix`
  across the tree in one pass per module (`--header-filter` on the module's
  headers; `clang-apply-replacements` merges the edits that come from many
  TUs).  A type named in a generated file changes in its generator
  (`src/tools/gen-*`, `--check` after).
- **C7. From C to C++** (section 2.4) with the library replacements of
  section 2.2 they need: `struct` spelling and `#define` constants first
  (Transformer), then by hand per module: macros, `void *` contexts,
  `memset`/`memcpy`, spans, output parameters, `goto` cleanups.
- **C8. The lint in vcc.**  `v++ --lint` for C++, rule by rule, each
  checked against clang-tidy on the tree, then the clang-tidy step keeps
  only what vcc cannot check yet.

C1 and C2 can start now.  C5 and C6 touch every file; they are best done
when few long branches are open, announced, and redone from the command
line on each rebase.

## 5. Decisions needed

1. **Function names**: decided 2026-11-28: snake_case `noun_verb`, as
   today (section 2.1); only types become CamelCase.
2. **Namespaces per module** before CamelCase types: decided 2026-11-28,
   C5 before C6, so each name changes once.
3. **Enumerators**: decided 2026-11-28: `enum class` with CamelCase values
   throughout; a table indexed by one casts in one helper.
4. **The C front end, codegen and `arch`**: decided 2026-11-28: all rules,
   not names only.
5. **clang-tidy in CI**: decided 2026-11-28: the container gets
   `clang-tidy-23` (C1).

## Sources

- LLVM Coding Standards, llvm.org/docs/CodingStandards.html
- C++ Core Guidelines, isocpp.github.io/CppCoreGuidelines (profiles: Pro.type, Pro.bounds, Pro.lifetime)
- MISRA C++:2023 (rule format)
- clang-tidy checks: `google-readability-casting`, `readability-identifier-naming`, `modernize-use-using`, `modernize-use-nullptr`; Clang Transformer, clang.llvm.org/docs/ClangTransformerTutorial.html
- Google, "Large-Scale Automated Refactoring Using ClangMR" (ICSM 2013)
