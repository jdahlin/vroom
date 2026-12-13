# The standard's examples as a conformance suite (steps SE0-SE8)

Status (2026-11-30): SE1-SE4 done for n4861: 590 of 950 examples extracted,
vcc passes 74.0 % of the language clauses' 1042 scored lines (63.3 % of 550
examples); the 31 wrong examples are triaged (SE8); see "First result" below.  SE2b and SE5-SE8 not started.

Prior work: `bench/cxx-spec-examples.py` (doc/PLAN-cxx-parse.md V2) extracted
the examples of P1's subclauses as parser tests, hand-annotated
(`src/test/cxx/parse/spec/`, 140 files, `// syntax-error` / `// semantic`).
It stays as it is; this suite is generated, never annotated, and scores the
whole analysis, so its harness is `bench/cxx-spec-conformance.py`.

vcc's C++ front end is measured mostly against clang's own tests
(`bench/cxx-sema.py`), which encode clang's behaviour, bugs included.  The
pilot audit of `[dcl.enum]` (`docs/audit/dcl.enum.md`, jdahlin/vroom#835: 47
probes, verdicts from the standard) found two vcc bugs those tests missed and
three places where clang 23, GCC 15 and MSVC 19.52 disagree with the
standard.  The standard's own examples are the cheapest source of such
probes: about a thousand of them, a third with a verdict on the line.  This
plan turns them into a generated test suite and a harness that gives one
number per draft: how much of that standard vcc implements.

## Measurements (C++20, n4861, `work/spec/cxx-spec/`)

Counted by a throwaway script (an example is `[*Example N*: ... — *end
example*]`, its code the ```` ```cpp ```` blocks inside it; a verdict line is
a `//` comment saying OK/well-formed, error/ill-formed or undefined
behavior).  The script is the seed of SE1's generator.

| clause | examples | with code | several blocks | `// ...` elisions | with a verdict | OK lines | error lines | UB lines | code lines |
|---|---|---|---|---|---|---|---|---|---|
| basic  |   74 |  68 |  7 |  0 |  30 |  55 |  43 |  7 |  879 |
| class  |  132 | 128 | 10 |  3 |  72 | 103 |  80 | 10 | 1496 |
| cpp    |   17 |  17 |  8 |  0 |   3 |   2 |   4 |  0 |  207 |
| dcl    |  177 | 176 | 20 | 11 | 109 | 143 | 181 |  2 | 1801 |
| depr   |   15 |  14 |  0 |  1 |   5 |   5 |   2 |  0 |   61 |
| diff   |    3 |   3 |  0 |  0 |   2 |   1 |   1 |  1 |   16 |
| except |   10 |  10 |  1 |  2 |   2 |   4 |   5 |  0 |  137 |
| expr   |   83 |  78 |  5 |  1 |  44 |  55 |  55 |  2 |  726 |
| intro  |    2 |   0 |  0 |  0 |   0 |   0 |   0 |  0 |    0 |
| lex    |   11 |   5 |  1 |  0 |   3 |   1 |   3 |  0 |   22 |
| lib    |  218 | 157 |  7 |  1 |  13 |  14 |  11 |  1 | 1186 |
| module |   18 |  18 | 11 |  0 |  15 |  22 |  24 |  0 |  269 |
| over   |   56 |  53 |  3 |  0 |  28 |  50 |  49 |  0 |  679 |
| stmt   |   14 |  14 |  2 |  4 |   4 |   1 |   4 |  1 |  114 |
| temp   |  215 | 209 | 17 |  1 | 115 | 141 | 142 |  0 | 2323 |
| **total** | **1045** | **950** | **92** | **24** | **445** | **597** | **604** | **24** | **9916** |

95 examples have no code (prose or a table); 92 have prose between code
blocks (`[dcl.enum]` Example 3 is three blocks), which belong to one test.
The library's 157 are mostly usage, rarely with a verdict: they test the
library (libc++ through vcc), not the language, and are counted apart.

Self-containedness, measured by compiling each example alone with
`clang++-23 -std=c++20 -fsyntax-only` and comparing clang's error lines with
the lines marked error/ill-formed:

| kind | examples | what it means |
|---|---|---|
| clang's errors = the marked lines | 511 | complete as written (301 with no error line at all) |
| fragment | 292 | an error not on a marked line says an undeclared name, a missing type or a statement at namespace scope: needs wrapping or earlier declarations |
| clang rejects an unmarked line | 115 | a fragment the heuristic missed, a verdict in prose ("is ill-formed" below the block), an error reported on the next line, or clang wrong: triage |
| clang accepts a marked line | 32 | clang wrong, an "error" that needs no diagnostic (IFNDR, "no diagnostic required") or a comment the regex misread: triage |

Samples:
- complete, verdicts on lines: `[dcl.enum]` Example 1
  (`enum E : int {}; enum E : int {}; // error: redeclaration`).
- complete, no verdict (accept and check values): `[dcl.enum]` Example 2,
  `enum { a, b, c=0 };` with "defines a, c and d to be zero" in prose.
- fragment, statement at namespace scope: `[dcl.enum]` Example 3,
  `if (*cp == blue) // ...`.
- fragment with elisions and earlier declarations: `[stmt.dcl]` Example 1,
  `void f() { // ... goto lx; // error ... X a = 1;` (`X` from the prose).
- undefined behavior (not diagnosable; a run-time or constant-evaluation
  test at most): `[stmt.dcl]` `static int s = foo(2*i); // undefined
  behavior: recursive call`.
- library: `[alg.lex.comparison]`, `[algorithms.parallel.exec]`: need
  `<algorithm>`, `<execution>` and a `std::` prefix.

vcc today on the 301 complete examples without an error line (`vpp -x c++
-std=c++20 -fsyntax-only`): 230 accepted, 56 refused ("not implemented
yet"), 15 rejected wrongly (among them `[basic.lookup.argdep]`,
`[dcl.spec.auto]`, `[expr.prim.lambda]`, `[over.match.funcs]`,
`[temp.dep.candidate]`, `[temp.res]`).  So the first measurement already
shows real bugs, as the pilot did.

## Which standards

`bench/cxx-spec.py --tag` clones any tag of github.com/cplusplus/draft and
knows the names of n4861 (C++20), n4950 (C++23) and n4659 (C++17).  The LaTeX
sources are on GitHub from C++14's drafts on (n4140 is C++14; C++11's n3337
predates the repository's LaTeX layout and needs checking in SE2).  Order:
C++20 (the front end's target), then C++23 (n4950), then C++17 (n4659) and
C++14 (n4140); C++11 only if its tag converts.  "The whole standard" is the
newest draft with the older ones as `-std=` variants of the same examples.

Side by side: `work/spec/cxx-spec/` stays C++20 (it is what the front end
cites); other drafts go to `work/spec/cxx-spec-n4950/` etc., so links and
citations of C++20 do not move.  Stable names are mostly stable across
drafts but not entirely (C++23 split and renamed some, e.g. `[basic.lookup]`
was rewritten by P1787); the generator keys an example by
(stable name, example number, hash of its code), and a manifest per draft
says which examples are identical in another draft.  An example identical in
two drafts is one test run under both `-std=`; one that changed is two
tests.  Examples removed in a later draft keep their older verdict under the
older `-std=` only.

## Extraction (SE1)

`src/tools/gen-spec-examples.py DRAFT_DIR OUT_DIR [--check]` reads the
generated Markdown (not the LaTeX: `cxx-spec.py` already resolved it) and
writes one file per example, never edited by hand:

- `// spec-example: [dcl.enum] Example 3, n4861 dcl.enum/10` header, the
  `-std=` it belongs to, then the code, its blocks in order with the prose
  between them as comments.
- Each verdict line gets an expectation as a trailing marker the harness
  reads, from the comment: `OK`/`well-formed` -> `accept`; `error`/
  `ill-formed` -> `reject`; `ill-formed, no diagnostic required` -> `ifndr`
  (not scored); `undefined behavior` -> `ub` (not scored at compile time);
  `#1`, `calls f(int)` and similar -> `note` (kept, scored only once a
  hand-written overlay (below) gives it a check, e.g. a `static_assert`).
  Lines without a comment are `accept` when the example has no error
  anywhere in prose.
- Wrapping, by rule, in order: (1) as written; (2) statements at namespace
  scope go into `void spec_example_body() { ... }`; (3) prepend the earlier
  examples of the same subclause; (4) the library examples get
  `#include <bits/...>` from `[headers]` for the names they use.  The first
  rule under which clang's errors match the marked lines is chosen, and the
  rule is recorded in the file.  Clang only chooses the wrapping, never the
  verdict.
- `// ...` elisions become nothing; `...` as an expression stays a
  fragment.
- What none of the rules makes self-contained goes to
  `src/test/cxx/spec/n4861/UNEXTRACTED.md` with the reason (needs a name
  only the prose defines, needs a second TU, needs a module partition, ...),
  not guessed.  Module examples with several TUs (`module` has 11 multi-block
  examples) become one file per TU when the blocks name their files.
- An overlay `src/test/cxx/spec/overlay.txt` (hand-written, small) can fix
  a verdict the regex misreads or add a check for a value stated in prose
  (`f` is 3 -> `static_assert(f == 3)`).  The overlay is the only
  hand-written input; each entry cites the paragraph.
- Completions (SE2b): a fragment whose intent is in the prose (a type `X`
  described only in words, a `// ...` that matters, a value stated but not
  checked) gets a hand-written prefix and/or suffix in
  `src/test/cxx/spec/completions/<stable.name>.<N>.cpp`, never in the
  generated file.  Each completion cites the paragraph it takes the missing
  piece from, is keyed by the hash of the example's code (a changed example
  in a later draft is flagged for review, not reused), and only adds
  declarations or checks: the example's own lines and verdicts are untouched,
  so the score stays the standard's.  The report counts completed examples
  apart, so the hand-written share is visible.

## Location (SE0)

The standard's text may not be redistributed (main moved `docs/cxx-spec/`
to `work/spec/cxx-spec`, made by `bench/fetch-testsuites.sh spec`, for that
reason), and the examples are its text.  So the tests are rendered outside
the tree and only what is ours is checked in:

- `src/tools/gen-spec-examples.py`: picks each example's wrapping with clang
  and writes `src/test/cxx/spec/<draft>/manifest.tsv` (test, rule, line of
  the example, expected verdict per line) and `UNEXTRACTED.md` (reason per
  example, no standard text); `--render` writes the tests from the manifest
  without clang into `work/spec/conformance-examples/<draft>/<clause>/
  <stable.name>.<N>.cpp` (`fetch-testsuites.sh spec` and CI do);
  `--check` (needs clang, ~45 s) says whether the manifest is current;
- `src/test/cxx/spec/overlay.tsv` and, later, `completions/`: hand-written
  corrections and completions (SE2b), our text only;
- `bench/cxx-spec-conformance.py` (harness), its baseline
  `src/test/cxx/spec/<draft>/results.tsv`.

The manifest keeps the suite reviewable in diffs (a rule or verdict that
changes shows there) without the text.  Hand audits like
`docs/audit/dcl.enum/` stay where they are.

## Harness and the number (SE3)

Its own script, `bench/cxx-spec-conformance.py`.  As built it reads vcc's
error lines (`vpp -x c++ -std=c++NN -fsyntax-only`, libc++ headers), not
cxx-sema's `-fcxx-dump=analysis`: the verdict is per line, and an error's
line is what the standard's comment is on.  vcc may stop at a function's
first error, so each error line is compiled in a variant of its own with the
other error lines blanked (line numbers kept; a line that opens or closes a
bracket is not blanked), and the accept lines in one variant with every
error line blanked.  Moving to the analysis dump (per declaration, and the
refusal's subclause) is a later refinement if line verdicts turn out too
coarse.  A refusal is an error saying "the rules of [X] are not implemented
yet" or "does not handle ... yet".

Per verdict line the outcome is:

| outcome | standard | vcc |
|---|---|---|
| pass | accept | accepts |
| pass | reject | an error on that line (or the declaration containing it) |
| refused | either | an error "the rules of [X] are not implemented yet" |
| wrong | accept | an error that is not a refusal |
| wrong | reject | accepts |
| collateral | accept | not reached / error elsewhere made the line unscored |

The number is `pass / scored lines`, by clause, by draft and overall, with
refused and wrong reported next to it: a refused line is missing work, a
wrong line is a bug (each gets a fix or an xfail with its TODO.md item, as
elsewhere).  An example scores 1 only when every line passes; both counts are
reported ("lines 71 %, examples 63 %").  `ifndr`, `ub` and unwrapped
examples are listed, not scored.  The headline is the C++20 language
clauses (not `lib`); `lib` and other drafts are separate rows.

CI: `--check` against `results.tsv` (no pass lost, no failing line passing),
in `src/ci-tests.cmake` (generic job, ~3 s at -j 8; `ci/setup-debian.sh` installs
libc++).  The generator's `--check` needs clang on every example (~45 s, 5
CPU minutes) and is run by hand when the generator or `work/spec/cxx-spec/`
changes, not in CI.  A pass gained updates the
baseline in the same commit (`--bless`).

## First result (n4861, 2026-11-30, after SE8's first triage)

`src/tools/gen-spec-examples.py`: 950 examples with code, 590 extracted,
360 in `UNEXTRACTED.md`.  Their reasons: an undeclared identifier (~100), no
template named (38), unknown type (30), a declaration without a type (28),
expected unqualified-id (25), several module declarations in one file (9),
a header the example names but does not show (`#include "X.h"`).  These are
SE2b's work.

`bench/cxx-spec-conformance.py` (~4 s):

| clause | lines | pass | refused | wrong | examples | pass |
|---|---|---|---|---|---|---|
| basic  |   71 |  85.9 % | 10 |  0 |  42 |  78.6 % |
| class  |  210 |  77.6 % | 39 |  8 | 108 |  70.4 % |
| dcl    |  311 |  74.9 % | 68 | 10 | 135 |  58.5 % |
| except |   10 |  40.0 % |  6 |  0 |   5 |  40.0 % |
| expr   |   99 |  72.7 % | 24 |  3 |  53 |  64.2 % |
| module |    7 |  42.9 % |  4 |  0 |   4 |  25.0 % |
| over   |   81 |  71.6 % | 21 |  2 |  38 |  65.8 % |
| stmt   |    9 |  88.9 % |  0 |  1 |   8 |  87.5 % |
| temp   |  221 |  66.1 % | 65 | 10 | 137 |  51.8 % |
| cpp, depr, diff, lex | 23 | 100 % | 0 | 0 | 20 | 100 % |
| **language** | **1042** | **74.0 %** | **237** | **34** | **550** | **63.3 %** |
| lib    |   44 |  68.2 % | 13 |  1 |  40 |  70.0 % |

## Triage of the wrong examples (SE8, 2026-11-30)

The first run had 43 wrong examples.  12 were the harness's or the
generator's doing and are fixed there:
- blanking an error line broke its neighbours: a line after `for (...)` or
  `x =` (`[stmt.iter]` 2, `[dcl.init.list]` 14), a member whose removal
  changed the class (`[dcl.init.aggr]` 8), a multi-line declaration
  (`[dcl.constexpr]` 1).  Now a line is blanked only after a complete
  statement, a multi-line one with its block; an accept line is wrong only
  when it fails both as written and with the error lines blanked;
- an error vcc puts on the containing declaration (`[class.union.anon]` 3)
  or at the first column of the next line (`[dcl.fct]` 5, "expected ';'")
  now counts for the line;
- `fatal error` was not counted, so an example that includes a header it
  does not show (`[temp.dep.candidate]`) was extracted;
- `if (c)  // ...` took the next line as its body (`[dcl.enum]` 3): the
  generator puts an empty statement there;
- `[temp.nondep]` 1's `h++` "could be diagnosed either here or at the point
  of instantiation" in a template never instantiated: `ifndr`, through
  `src/test/cxx/spec/overlay.tsv`.

The 31 left are vcc bugs.  Clang 23 agrees with the standard on every one.

vcc accepts an error line (26):
| example | line | the rule |
|---|---|---|
| `[class.access.spec]` 3 | `enum E: int { e0 };` redeclared with other access | [class.access.spec]/4 |
| `[class.access.spec]` 4 | `A* p;`: injected-class-name of a private base | [class.access.spec]/5 |
| `[class.base.init]` 5 | `A() : v(42) { }`: reference member bound to a temporary | [class.base.init]/8 |
| `[class.protected]` 1 | `&B::i`, `B::j = 5` from a derived class's friend | [class.protected]/1 |
| `[class.virtual]` 8 | `struct Error : VB1, VB2`: no unique final overrider | [class.virtual]/2 |
| `[dcl.constexpr]` 1 | `int next(constexpr int x)` | [dcl.constexpr]/1 |
| `[dcl.init.aggr]` 8 | `int n = B{}.n;` in B's own default member initializer | [dcl.init.aggr]/8 |
| `[dcl.init.ref]` 6 | `Banana &&b = Enigma();` through a conversion to a class | [dcl.init.ref]/5 |
| `[dcl.link]` 4 | `extern "C" int x();` beside a global variable `x` | [dcl.link]/6 |
| `[dcl.link]` 5 | `extern "C" static void g();` | [dcl.stc]/1 |
| `[dcl.stc]` 2 | `g(a)`, `f()` with an incomplete class type | [expr.call]/7 |
| `[namespace.udecl]` 13 | `d->x()`: A an ambiguous base | [namespace.udecl]/16 |
| `[expr.const]` 3 | `constexpr int x = incr(k);` | [expr.const]/5 |
| `[expr.new]` 6 | `new (0) S` with only a non-placement `operator delete` | [expr.new]/27 |
| `[expr.prim.this]` 2 | `sizeof(*this)` in a nested class's member | [expr.prim.this]/2 |
| `[over.load]` 2 | `void i() const;` beside `void i() &;` | [over.load]/2.3 |
| `[stmt.return]` 2 | `return A();` with a private destructor | [stmt.return]/2 |
| `[temp.arg.template]` 4 | `S<Y>`: P not at least as specialized as Y | [temp.arg.template]/3 |
| `[temp.class.spec]` 5 | partial specialization `A<X,&array>` of dependent type | [temp.class.spec]/9 |
| `[temp.dep.type]` 4 | `typename A<T>::other` not in the current instantiation | [temp.dep.type]/6 |
| `[temp.local]` 3 | `typename Derived::Base`: ambiguous injected name | [temp.local]/4 |
| `[temp.local]` 4 | `::X* p4;` without a template argument list | [temp.local]/1 |
| `[temp.mem]` 2 | `void S<T>::g(U) { }` matching no member | [temp.mem]/1 |
| `[temp.names]` 2 | `p->alloc<200>()` without `template` | [temp.names]/3 |
| `[temp.names]` 3 | `a.template f(t)` without an argument list | [temp.names]/5 |
| `[temp.res]` 1 | `T::A* a7;`: a7 undeclared | [temp.res]/8 |

vcc rejects valid code (5):
| example | what vcc says | the rule |
|---|---|---|
| `[class.special]` 1 | `this->A::operator=(s)`: "shall name a member" | [class.special]/7 |
| `[dcl.spec.auto]` 5 | `int (*p)(int*) = &f;` over two deduced-return templates | [dcl.spec.auto]/13 |
| `[over.match.funcs]` 2 | inherited constructors and #4: "no viable function" | [over.match.funcs]/8 |
| `[temp.inst]` 11 | `S() requires C<T>` and `S() requires D<T>`: "declared twice" | [temp.inst]/17, [class.mem] |
| `[any.nonmembers]` 2 | `any_cast`: "ambiguous" (library) | [any.nonmembers] |

Each fix turns its lines to pass (`--check` then asks for `--bless` in the
same commit).  TODO.md lists them under "C++: the standard's examples".

## Other compilers (SE6)

`--compilers clang,gcc,msvc` runs clang++-23, g++-15 and cl (the `msvc`
skill, under Wine) on the same files with `-std=` / `/std:` and records each
one's per-line outcome in `results.tsv`.  Where all of them disagree with the
standard, the line is reviewed: a misread verdict (fix the overlay), a known
DR (cite it), or a compiler bug.  Bugs go to `doc/UPSTREAM-BUGS.md` only when
worth reporting (reproduced on the compiler's trunk, not already filed).
This is report data, not part of vcc's score.

## Steps

### SE0: location and format
Deliverable: this plan merged; the file header and `manifest.tsv` columns
fixed.  Status: done (this file; `src/test/cxx/spec/n4861/` holds the
manifest, the tests are rendered into `work/spec/`).

### SE1: generator, pilot clauses
`src/tools/gen-spec-examples.py` for `[dcl.enum]`, `[dcl.init]`,
`[temp.res]`, `[over.match]`, `[basic.lookup]` (n4861).  Verified: every
pilot example extracted or in `UNEXTRACTED.md`; the `[dcl.enum]` tests agree
with the hand audit's verdicts; `--check` is idempotent.  Status: done for
all of n4861 at once (SE2); `--check` reproduces the tree.  The comparison
with docs/audit/dcl.enum (jdahlin/vroom#835) is still to do.

### SE2: all of n4861
All clauses; wrapping rules tuned until the "clang rejects an unmarked line"
and "accepts a marked line" buckets are only real clang disagreements or
overlay entries.  Verified: counts match this plan's table (±the tuned
heuristics, explained); every unextracted example has a reason.  Status:
done, 597 / 950 (the table's 511 complete plus the rules' wrapping); tuning
the buckets is left to SE2b.

### SE2b: completions for fragments
A completion (see Extraction) for each fragment the wrapping rules leave
unextracted, `dcl`, `class` and `temp` first.  Verified: each completion
cites its paragraph; with the completion, clang's errors fall on the marked
lines or the difference is explained; the report shows "N completed, M
unextracted with reason".  Status: not started.

### SE3: harness and baseline
`bench/cxx-spec-conformance.py` with the outcome table above, report by
clause; `results.tsv` baseline.  Verified: on the pilot, every refused/wrong
line inspected by hand once; the 15 wrongly rejected complete examples found
in measurement appear as wrong.  Status: done (line verdicts from error
lines, see the Harness section); the hand inspection of every wrong line is
SE8.

### SE4: CI
`--check` in `src/ci-tests.cmake` (generic job) and the generator's `--check`.
Verified: CI time under 5 s; a deliberately broken front end change fails
it.  Status: done in `src/ci-tests.cmake` (generic job, ~3 s); a baseline
line flipped by hand fails it.  The generator's `--check` stays manual (~45 s).

### SE5: C++23
`bench/cxx-spec.py --tag n4950 --out work/spec/cxx-spec-n4950`, then the
generator; identical examples shared via the manifest.  Verified: C++23's
number reported beside C++20's; examples new in C++23 listed.  Status: not
started.

### SE6: other compilers
`--compilers`; disagreements reviewed; `doc/UPSTREAM-BUGS.md` entries for
real bugs.  Verified: the three `[dcl.enum]` disagreements of the pilot
reproduce.  Status: not started.

### SE7: C++17 and C++14
n4659, n4140 (and n3337 if it converts).  Verified: per-draft numbers;
examples removed or changed between drafts tested under the right `-std=`.
Status: not started.

### SE8: fix what it finds
Status: first triage done (above): 12 of 43 wrong examples were the harness's,
31 are vcc bugs, none fixed yet.
The wrong lines, most frequent subclause first, each fix with its line
turned to pass; refusals feed `PLAN-cxx-sema.md`.  Status: ongoing once SE3
lands.
