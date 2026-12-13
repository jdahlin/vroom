# PLAN-modernize: clang-tidy's modernize checks on vcc

Status: all modules migrated 2026-12-06; avoid-c-arrays by hand next.

Goal: vcc's own C++ passes a fixed list of clang-tidy's `modernize-*`
checks, migrated module by module with no change in behaviour.  An
easy-to-read, modern code base matters more than the style the tree has
today: where `PLAN-cxx-style.md` or rule 14 of `RESEARCH-cxx-style.md`
(`auto` only for lambdas, range-`for` and syntax views) disagree with a
check below, the check wins.

## The machinery (already on main)

Nothing new is needed to hold the result: the style work (PLAN-cxx-style
C1) built it.

- `.clang-tidy` at the top lists the enforced checks by name (no wildcard:
  a clang-tidy upgrade cannot change the gate).
- `bench/cxx-lint.py` runs them over `compile_commands.json` and compares
  the count per check and file with `bench/cxx-lint-baseline.json`: a count
  may only fall.  CI runs it (`cmake --workflow --preset generic`).
- `bench/refactor.py tidy CHECKS PATH --commit --enforce CHECKS` applies
  the fix-its, builds (unity and `cplusplus-check`), compares the defined
  symbols and `vcc-same.py`'s outputs with HEAD's, runs the vcc suite, and
  commits with the checks added to `.clang-tidy` and the baseline blessed.
  So each module's step also ratchets the modules after it.

## Checks

Enabled (in this order of rollout, cheap and mechanical first):
`redundant-void-arg`, `use-bool-literals`,
`unary-static-assert`, `use-using`, `concat-nested-namespaces`,
`use-equals-default`, `use-equals-delete`, `use-override`,
`raw-string-literal`, `loop-convert`, `return-braced-init-list`,
`use-auto`, `use-std-bit`, `type-traits`,
`use-transparent-functors`, `use-structured-binding`,
`use-default-member-init`, `use-constraints`, `use-noexcept`,
`min-max-use-initializer-list`, `avoid-bind`,
`avoid-c-style-cast`, `use-designated-initializers`, `avoid-c-arrays`,
`use-nullptr`.

Scoping:
- `use-designated-initializers` leaves out the generated `.inc` tables
  (19,501 of its 23,096 findings: `x86-stencils.inc`, `ppdata*.inc`,
  `a64sysreg.inc`, `identifier.inc`, ...): they are data a tool writes, not
  code anyone reads line by line.  A generator may emit designators later.
- `use-nullptr` leaves out the C++ front end (all 1,820 findings): there a
  0 clang-tidy reads as a null pointer is an index type's, and absence is
  `optional<T>`/`checked_span` (`vtest check cxx-nullptr`), as `migrate.sh`
  already decided.
- `avoid-c-arrays` has no fix-it: `std::array` (allowed by
  `vtest check std-headers`) by hand, `NOLINT(modernize-avoid-c-arrays): why`
  where the array is an ABI or I/O layout, a flexible member, or a string
  literal's buffer.

Disabled, with the reason:
- `avoid-setjmp-longjmp`: `vjob_fail`'s failure path is a longjmp.
- `avoid-variadic-functions`: printf-style formatting (`format.h`, diag).
- `pass-by-value`: assumes cheap moves; vcc's types are arena handles.
- `use-nodiscard`: marks nearly every getter; a narrower rule later.
- `use-trailing-return-type`: churn on every signature, no gain in reading.
- `use-integer-sign-comparison`: it turns `static_cast<uint64_t>(v) <=
  UINT32_MAX` into `std::cmp_less_equal(v, UINT32_MAX)`, which is true for a
  negative v where the cast made it false.  vcc builds with `-Wsign-compare
  -Werror`, so every mixed comparison in the tree has such a cast, and each
  rewrite may change behaviour: x86-64's immediate selection emitted `movl`
  for a negative 64-bit constant (235 vcc-same.py outputs changed).
- `deprecated-headers`: `<cstring>`, `<cstdlib>` and the like are not on
  `vtest check std-headers`'s list (the C headers stay).
- `macro-to-enum`: it makes anonymous enums at global scope, which the
  namespace and `enum class` checks reject; `defines.py` (PLAN-cxx-style C7)
  turns literal `#define`s into `constexpr` instead.
- `use-std-print`, `use-std-format`, `use-std-numbers`, `use-ranges`,
  `use-starts-ends-with`, `use-string-view`, `use-scoped-lock`,
  `use-emplace`, `make-unique`, `make-shared`, `shrink-to-fit`: they need
  headers or allocating types that `vtest check std-headers` bans.
- `deprecated-ios-base-aliases`, `replace-auto-ptr`,
  `replace-random-shuffle`, `replace-disallow-copy-and-assign-macro`,
  `use-uncaught-exceptions`: nothing in the tree they apply to.

## Stages

0. Measure (this document).
1. `common/`, `port/` (and their headers).
2. `vir/`, `codegen/vir/`, `arch/*/vir/`.
3. `frontend/cplusplus/` by subdirectory; then `frontend/c`, `frontend/pp`,
   `frontend/lex`, `diag`.
4. The rest: `as`, `arch/*/as`, `obj`, `ld`, `platform/*`, `codegen`,
   `arch/*/codegen`, `driver`, `server`, `utils`, `bin/*`.
5. Docs: AGENTS.md's C++ bullet, PLAN-cxx-style, RESEARCH-cxx-style rule 14.

Each module: `bench/refactor.py tidy CHECKS PATH --headers RE --commit
--enforce CHECKS`, hand fixes for what has no fix-it, then
`bench/cmake --no-unity`, `vtest check std-headers`,
`bench/quality.py --check`, the C++ source checks (`cxx-spec-refs`,
`cxx-spec-anchors --check`, `cxx-nullptr --check`); the C++ front end also
`cxx-fe-bench.py --against` (budget +0.5% instructions), hot paths
`bench/vbench.py gate` (1%).  One module per commit, nothing else in it;
one PR per stage.  Before the last PR: `vcc-ctests.py` at -O0..-O3,
`cxx-run.py`, `cxx-sema.py --check`, `vcc-sema.py batch` and `run`,
`vcc-diff.py cmp --kernel`.

## Baseline (2026-12-06, clang-tidy 23.1.6)

29,227 findings of the enabled checks over `src/` (443,803 lines of
`.cpp`/`.h`, `headers/`, `runtime/` and `test/` left out):

| check | findings |
|---|---|
| use-designated-initializers | 23,096 |
| avoid-c-arrays | 2,364 |
| use-nullptr | 1,820 |
| use-auto | 773 |
| use-integer-sign-comparison | 241 |
| deprecated-headers | 231 |
| macro-to-enum | 207 |
| redundant-void-arg | 204 |
| avoid-c-style-cast | 90 |
| loop-convert | 75 |
| return-braced-init-list | 61 |
| use-bool-literals | 40 |
| raw-string-literal | 22 |
| use-using | 3 |

Per module (the generated tables apart):

| module | total | use-designated-initializers | avoid-c-arrays | use-nullptr | use-auto | use-integer-sign-comparison | deprecated-headers | macro-to-enum | redundant-void-arg | other |
|---|---|---|---|---|---|---|---|---|---|---|
| (generated tables, .inc) | 19501 | 19501 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| frontend/cplusplus | 3356 | 549 | 686 | 1820 | 129 | 13 | 39 | 3 | 0 | 117 |
| frontend/c | 1131 | 589 | 367 | 0 | 67 | 59 | 10 | 2 | 21 | 16 |
| arch/x64/as | 1014 | 875 | 123 | 0 | 7 | 8 | 0 | 0 | 0 | 1 |
| arch/a64/as | 828 | 727 | 72 | 0 | 10 | 12 | 1 | 0 | 2 | 4 |
| codegen/vir | 298 | 74 | 143 | 0 | 34 | 28 | 2 | 7 | 3 | 7 |
| frontend/pp | 296 | 112 | 95 | 0 | 39 | 9 | 12 | 0 | 10 | 19 |
| ld | 242 | 32 | 43 | 0 | 140 | 6 | 8 | 0 | 12 | 1 |
| platform/win | 226 | 90 | 43 | 0 | 37 | 2 | 9 | 0 | 37 | 8 |
| vir | 197 | 45 | 81 | 0 | 16 | 10 | 2 | 4 | 7 | 32 |
| platform/darwin | 181 | 103 | 42 | 0 | 19 | 2 | 12 | 0 | 1 | 2 |
| as | 162 | 42 | 55 | 0 | 42 | 13 | 4 | 0 | 2 | 4 |
| codegen | 154 | 34 | 42 | 0 | 33 | 8 | 1 | 21 | 4 | 11 |
| driver | 153 | 53 | 62 | 0 | 10 | 4 | 4 | 2 | 11 | 7 |
| server | 150 | 30 | 68 | 0 | 14 | 5 | 6 | 0 | 21 | 6 |
| frontend/lex | 143 | 65 | 31 | 0 | 9 | 3 | 6 | 10 | 11 | 8 |
| arch/x64 | 141 | 0 | 6 | 0 | 0 | 0 | 0 | 132 | 0 | 3 |
| arch/x64/codegen | 127 | 21 | 73 | 0 | 16 | 8 | 2 | 2 | 4 | 1 |
| diag | 109 | 22 | 31 | 0 | 11 | 2 | 26 | 0 | 0 | 17 |
| port | 92 | 3 | 17 | 0 | 8 | 2 | 20 | 0 | 36 | 6 |
| arch/a64/codegen | 92 | 8 | 32 | 0 | 13 | 30 | 0 | 4 | 2 | 3 |
| common | 84 | 0 | 45 | 0 | 10 | 1 | 15 | 0 | 11 | 2 |
| utils | 83 | 16 | 32 | 0 | 8 | 3 | 19 | 2 | 0 | 3 |
| arch/a64/vir | 76 | 21 | 29 | 0 | 14 | 4 | 0 | 4 | 0 | 4 |
| arch/x64/vir | 71 | 4 | 49 | 0 | 16 | 2 | 0 | 0 | 0 | 0 |
| bin/vpp | 51 | 11 | 23 | 0 | 4 | 0 | 11 | 0 | 1 | 1 |
| codegen/walk | 45 | 7 | 10 | 0 | 9 | 4 | 1 | 11 | 2 | 1 |
| bin/virtest | 35 | 16 | 15 | 0 | 0 | 0 | 3 | 0 | 1 | 0 |
| bin/viralloc | 29 | 16 | 8 | 0 | 0 | 0 | 4 | 0 | 1 | 0 |
| codegen/opt | 27 | 9 | 6 | 0 | 12 | 0 | 0 | 0 | 0 | 0 |
| bin/vcc | 23 | 1 | 9 | 0 | 1 | 2 | 6 | 0 | 1 | 3 |
| bin/lextest | 21 | 9 | 6 | 0 | 2 | 0 | 4 | 0 | 0 | 0 |
| bin/vasm | 18 | 10 | 2 | 0 | 1 | 0 | 4 | 0 | 1 | 0 |
| obj | 16 | 0 | 7 | 0 | 7 | 0 | 0 | 0 | 2 | 0 |
| arch/a64/ld | 12 | 0 | 0 | 0 | 12 | 0 | 0 | 0 | 0 | 0 |
| codegen/rec | 7 | 1 | 2 | 0 | 4 | 0 | 0 | 0 | 0 | 0 |
| arch/x64/ld | 7 | 0 | 2 | 0 | 5 | 0 | 0 | 0 | 0 | 0 |
| platform/linux | 7 | 0 | 1 | 0 | 6 | 0 | 0 | 0 | 0 | 0 |
| frontend/itanium | 6 | 0 | 4 | 0 | 2 | 0 | 0 | 0 | 0 | 0 |
| codegen/flow | 5 | 0 | 1 | 0 | 4 | 0 | 0 | 0 | 0 | 0 |
| frontend | 4 | 0 | 1 | 0 | 2 | 0 | 0 | 0 | 0 | 1 |
| arch/a64/obj | 4 | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 3 |
| protocol | 3 | 0 | 0 | 0 | 0 | 0 | 0 | 3 | 0 | 0 |

## Progress

All modules done 2026-12-06 (on main 9369734ac), one commit each, made by
`src/tools/refactor/modernize.sh` and checked by `refactor.py check`
(unity build, `cplusplus-check`, defined symbols, `vcc-same.py` 7032/7032
outputs identical in c0, c2, x2, `vcc-ctests.py --suite vcc`); the C++
front end's steps also `cxx-run.py` -O0123 on a rebuilt `build/linux/src`
(refactor.py builds into `build/refactor/new`: run the harnesses on a
fresh build), the linker's `vlink-opts.py` and `vlink-dyn.py`.  Hand
fixes, each named in its commit: `std::atomic_ref` for the lexer's
dispatch table, two of use-auto's self-referencing initializers (ld).  One
symbol disappeared by design: `token_end_find`'s `ops` table, folded into
its loop.

`loop-convert` is left out of the C++ front end (`NOLOOP=1`): its analysis
walks worklists that grow inside the loop (`postponed_bodies`,
`deferred_class_instantiations`, `pending_uses`, ...), where a range-for
skips the new entries and reads through a reference the growth moved.  The
first run converted 77 loops there, and `cxx-run.py`'s
postponed-bodies-grow failed at -O2 and -O3 (`vcc-same.py` cannot see it:
no C input reaches those paths).  Everywhere else the converted loops walk
fixed tables (each checked).  An index loop over a growing worklist gets
`// NOLINT(modernize-loop-convert): grows in the loop`.

| module | files | added | removed | net lines | commit |
|---|---|---|---|---|---|
| vir | 12 | 203 | 160 | +43 | 8789bbc0c |
| codegen/vir | 24 | 332 | 175 | +157 | bc800a169 |
| arch/*/vir | 17 | 81 | 62 | +19 | c7c20f249 |
| frontend/cplusplus/abi | 7 | 63 | 43 | +20 | 3b2cafbf3 |
| frontend/cplusplus/diff | 1 | 1 | 1 | +0 | 72abf0bb0 |
| frontend/cplusplus/driver | 1 | 1 | 1 | +0 | 0b4a61cf5 |
| frontend/cplusplus/dump | 5 | 14 | 8 | +6 | 13ac4c1dc |
| frontend/cplusplus/lexer | 11 | 117 | 52 | +65 | b33649800 |
| frontend/cplusplus/preprocessor | 7 | 204 | 103 | +101 | 7932b2132 |
| frontend/cplusplus/parser | 7 | 127 | 79 | +48 | dee74b00e |
| frontend/cplusplus/sema | 55 | 513 | 420 | +93 | 10f1852f2 |
| frontend/cplusplus/lower | 15 | 38 | 36 | +2 | 5d153dd84 |
| frontend/cplusplus | 4 | 47 | 42 | +5 | fd2f926cc |
| frontend/lex | 2 | 110 | 106 | +4 | ef85bf246 |
| frontend/pp, diag | 34 | 371 | 283 | +88 | 57f80fb5b |
| frontend/c | 47 | 2030 | 806 | +1224 | 434a36cc9 |
| as, arch/*/as | 22 | 4761 | 1544 | +3217 | 1bb1e6d85 |
| obj, platform | 11 | 191 | 147 | +44 | b70149115 |
| ld | 45 | 233 | 247 | -14 | 88dabe96b |
| codegen | 23 | 179 | 145 | +34 | 9e642c69b |
| arch/*/codegen | 18 | 78 | 81 | -3 | 06925ba8b |
| driver, server, utils | 24 | 253 | 208 | +45 | 9dcf64982 |
| bin | 7 | 247 | 94 | +153 | 0346b77c4 |
| platform/win: the PE linker's parts, clang-tidy's modernize fix-its | 6 | 264 | 210 | +54 | 136362861 |
| the rest of src | 26 | 101 | 105 | -4 | 0295d7195 |
| **total** | | 10559 | 5158 | **+5401** | |

| check | left in code | left in generated .inc |
|---|---|---|
| avoid-c-arrays | 1939 | 427 |
| avoid-c-style-cast | 32 | 0 |
| loop-convert | 44 | 3 |
| return-braced-init-list | 0 | 11 |
| use-auto | 2 | 1 |
| use-designated-initializers | 0 | 19501 |
| use-nullptr | 1820 | 0 |
| use-using | 2 | 0 |

The net is +5,401 lines, nearly all from `use-designated-initializers` in
hand-written tables (`as`, `frontend/c`): each positional entry became one
with field names, often split over lines by clang-format.

What is left is counted by `bench/cxx-lint-baseline.json` (none may be
added, CI's `cxx-lint`): `avoid-c-arrays` has no fix-it (by hand,
`std::array` or a NOLINT with the reason); `use-nullptr` in the C++ front
end stays (its own `cxx-nullptr.py` rule); `loop-convert` in the C++ front
end (above); the generated tables keep their designator-free form; the
rest, a few dozen, had fix-its that would not apply (macros, conflicting
edits).

## avoid-c-arrays (2026-12-06)

No fix-it, so `/tmp` scripts (kept out of the tree) rewrote what compiled:
a declaration `T a[N]` becomes `std::array<T, N> a`, an unsized table
`std::to_array<T>({...})`, a line `T a[4], n = 0;` one declaration per name;
where the array decayed the use gets `.data()`, an `int` index
`static_cast<size_t>` (`-Wsign-conversion -Werror`).  A declaration whose uses
the script could not repair keeps its C array.  Three commits on PR 995:
2,368 findings -> 1,418 (the baseline counts them).  What stays: the generated
tables (`syntax-views.inc` 344, other `.inc` 85: the generators own their
form), headers that C code includes, arrays used inside macros, designated
array initializers (`[ENUM] = value`, 163), two-dimensional tables, and
declarations of function-local arrays passed where `.data()` cannot be
written.  Each of those is a hand edit or a NOLINT with the reason; none may
be added.
