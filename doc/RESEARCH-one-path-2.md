# One path per question, part 2: the rest of the toolchain

2026-12-16, at `94604397f` (PR 1402's head, steps A to D of `RESEARCH-one-path.md` done).
Question: where else can code go, because several paths answer one question, because it
predicts what a general operation would say, or because nothing needs its answer?
Steps 7 to 11a are done (2026-12-16, "What 7 to 11a gave" below); the rest is not.

**Answer.** The surest reductions are now outside the C++ front end:

- C optimizations on the AST that no longer change a single object: about -2,000.
- The C declaration replay, off by default: -4,475.
- The C header cache, which costs a single compile instructions: about -3,400.
- Generated tables that repeat each other: about -5,600, of data and not of logic.

The C++ front end's candidates (7 to 11a) are small. Read block by block they come to about
-1,250 lines together, where the first version of this document guessed -1,950 to -4,450:
the paths are long because each context has its own rules, not because they repeat.

## Ranking

In the recommended order. "Counted" is from file or function boundaries; "guess" is a
guess, and step D (-1,000 to -2,000 estimated, -202 achieved) shows how far one can be
off. "Read" means that I listed the blocks a shared function replaces, counted them, and
estimated the new code. "Counted" covers the lines that go, not the new code. Do not add
the nets up.

| | Question or code | Lines today | Net lines | Basis | Evidence | Risk |
|---|---|---|---|---|---|---|
| 1 | C optimizations on the AST that change no object | 2,010 | **about -2,000**, and -307 of tests | counted | objects identical with each one off | low |
| 2 | Generated or left-over code nothing uses | ~2,100 | **about -2,100** (1,793 generated) | counted, ~150 guessed | no include, no creator | low |
| 3 | C declaration replay | 4,475 | **-4,475**, hooks ~-80 | counted; hooks guess | off unless `VCC_DR` is set | low; needs the owner's yes |
| 4 | C header cache and declaration snapshots | 3,426 | **-3,426**, hooks ~-400 | counted; hooks guess | one compile: 27-31 % fewer instructions without it | `--batch` slower; needs the owner's yes |
| 5 | One `__has_*` answer, stored per target | ~7,300 rows | **-3,856**, up to ~-3,800 more | counted; the rest guess | 0 conflicting values; C++ has two more sets, which disagree | low; generated data |
| 6 | VEX encodings that follow from the SSE rows | 132 rows | **-792** | counted | 99 of 132 rows derivable | low-medium |
| 7 | May the selected function or member be used here | 24 access checks, 243 lines | **about -150** | read | 13 of 458 programs: a check is forgotten | low-medium |
| 8 | Which attributes apply to what is declared | ~950 in declaration paths | **about -200** | read | 164 of 726 programs | medium |
| 9 | What does this declarator declare or redeclare (step E) | 8,048, of which ~930 repeat | **about -450** | read | 39 of 306 and 53 of 855 programs | medium-high |
| 10 | Explicit specialization and instantiation | 2,095, of which ~300 repeat | **about -200** | read | 47 of 338 programs | medium |
| 11a | Is it constant: ask the byte writer | ~320 | **about -250** | read | 33 of ~367,000 initializers differ | low-medium |
| 11b | Bytes from the value, without a tree between | 1,291 | -300 to -600 | guess | none needed: same answer, two forms | high |
| 12 | Refusals no test reaches | 965 of 1,740 sites, 2,842 lines | 0 to -1,500 | sites counted, net guess | coverage | medium: a refusal may hide a miscompile |
| 13 | C through the shared VIR library (CV9) | 24,000-27,000 | -13,000 to -18,000 | old side counted, new side guess | `PLAN-cxx-vir.md` | high; a project |

Smaller, each a guess: the C walker as a template over its only target (-500 to -700;
skip it if 13 is near), `x64_function_print` beside `x64_function_commit` (-300), the LSDA
writer per CPU (-170 to -200), dynamic sections in the linker twice (-200), constant helpers
repeated per VIR pass (-150 to -200), `ld/objcopy.cpp`'s own string table (-130).

## What 7 to 11a gave

Lines of `src/frontend` and `src/include`, without tests and documents.

| Step | Estimated | Achieved | What is one now |
|---|---:|---:|---|
| 7 | -150 | **-115** | `member_access_allowed`, the access check of every use of a member's name |
| 8 | -200 | **-159** | `GnuAttributeSet`, with one join and one function that writes it to an entity |
| 9 | -450 | **-174** | `redeclares`, `defines_member`, `declare_name`, `same_signature`, `linked_function` |
| 10 | -200 | **-100** | `declarator_apart`, for a declarator whose entity is not known yet |
| 11a | -250 | **-329** | `ConstantData`: the verdict on constant data is the bytes themselves |
| Together | -1,250 | **-877** | |

Step 9 stopped where a shared function no longer removed lines: a friend function's own
lookup keeps its messages and its Microsoft rules, and most of `member_redeclaration` is the
choice among constrained members, which no other declaration makes.

They also corrected behaviour: access checks that were forgotten (a temporary's destructor,
allocation functions, public members of a private base), initializers that clang makes
constant data and vcc did not compile, explicit instantiation of a member conversion
function, and a redeclaration without the first's `noexcept` (27 of 5,600 generated pairs
of declarations, none in the other direction).

Found and left:

- An explicitly specialized constructor or destructor followed by the template's own
  out-of-class definition is called a redefinition.
- An explicit instantiation of a member conversion function that the template defines
  outside the class is not implemented.
- `enable_if(false)` on a conversion function, and an overloaded static member function
  called through a privately inheriting class, are accepted.

**11b was measured and is not worth doing.** With constant data taken from the evaluator's
value only, 26 of 3,018 run programs lose their constant initialization, and OpenTTD takes
0.28 % more instructions. The tree stays in any case, because the evaluator reads it.

## How it was checked

- **Switched off and compared.** In a temporary build, each candidate pass returned at
  once, and the object was compared byte for byte with the normal one: sqlite, zlib,
  `src/test/vcc` and the GCC torture tests. The files that build are 2,108 (x86-64) and
  1,739 (arm64). This is the strongest evidence here, and it is cheap.
- **Section garbage collection** of `v++`, `vlink`, `vasm`, `vtest`, `virtest` and
  `viralloc`: about 150 lines of product code are statically unreachable.
- **Run-time coverage** of 110 suite runs, then of clang's C++ tests, the standard's
  examples and our own C++ tests (9,113 files) through `v++` directly. The direct run is
  needed: a suite's forked children leave without writing their counters, so the suites
  alone show tested code as never run.
- **Generated programs**, accept/reject against clang++ 23 in C++20. This misses a wrong
  choice when both accept.
- **Repeated texts**: error and refusal messages, citations, and quoted rules.
- Two subagents read the code generator with VIR and the CPUs, and the assemblers,
  linkers, driver and C front end. What I checked of theirs is marked "confirmed".

## 1. C optimizations on the AST that change no object

The C path optimized the AST before VIR existed. VIR now does the same work. C++ never
runs these passes: only the C walker calls them.

**How far the evidence goes.** For the sibling calls and `em_mulconst` the reason is in the
code: nothing reads the one's result, nothing calls the other. The dead records act only on
`e->discarded_scalar`, which only the C walker sets. Value reuse and constant control rest
on the comparison alone, and that covers sqlite, zlib and small tests. Compare the kernel
and FFmpeg as well before deleting those two.

| Pass | Where | Lines | Effect of switching it off |
|---|---|---:|---|
| Value reuse | `codegen/opt/sibling-values.cpp`, `flow/values.*` | 525, ~40 in the walker | none |
| Sibling calls | `codegen/opt/tail-borrow.cpp`, 147 lines of `opt/tail.cpp`, ~30 in the prepass | 788 | none |
| Constant control | `codegen/opt/control.cpp` | 135 | none |
| Dead x86-64 records | `arch/x64/codegen/dead.cpp`, `flow/graph.cpp`, `maskflow.cpp`, `flow.h` | 493 | none |
| `em_mulconst` | `codegen/opt/mulconst.cpp` | 33 | only its unit test calls it |

- "None" for the first two and the records is every file above at `-O1` and `-O2` on both
  CPUs. Constant control was compared at `-O2` (3,013 compiles) and for part of the tests
  at `-O0`, not at `-O1`. arm64's zlib lacks three files that do not build.
- The sibling-call analysis writes `e->sibling`, which nothing reads (confirmed); VIR finds
  its own. Keep `em_tail_caller_ok`, `em_tail_target_ok` and `em_tail_returns_twice`.
- `x64_dead_budget` ran in no suite.
- Compile time can only fall: these passes still run. On sqlite (`-O0` build of vcc) value
  reuse and the borrow analysis are 0.1 % of the instructions, so expect no visible gain.
- First step: delete one pass per commit and compare the objects.

**Nearly nothing**, the next candidates, about -430 lines: `cmpbounds.cpp` (138),
`unusedinit.cpp` (136), `repeated.cpp` (66), `double-unary.cpp` (37), `divpow2.cpp` (36) and
`xor-not.cpp` (21) change one to four files per CPU, mostly the test written for them, and
not sqlite or zlib on x86-64 (nor zlib on arm64; arm64's sqlite was not compared for these). Add the missing rule to VIR's simplifier, where C++ gets it too.

**These earn their place:** `identity`, `mulshift` and `sdivpow2` (sqlite changes), and
arm64's record passes `dead`, `fold`, `exts` and `flags`. arm64's `slots` is the weakest
(about -550 to -650 lines): without it 94 of 3,478 objects grow, sqlite by 60 bytes of
1.25 MB. arm64's first `copies` call changed one object, sqlite, by 4 bytes.

## 2. Code nothing uses

- `frontend/cplusplus/ext/clang/feature-checks.inc`, 1,793 generated lines: nothing includes
  it (confirmed). `tools/gen-cplusplus-data.py` still writes it, so the copy in use,
  `parser/ext/clang/feature-checks.inc`, is out of date. Fix the generator's path as well, and the names it
  writes: `builtin`, where the enumerator is now `CheckKind::Builtin`.
- `include/frontend/library-builtins.inc` (23), `frontend/c/builtin-sema.inc` (10) and the
  latter's generator (61).
- `AstNodeCallInto` and `AstNodeResultObject`: left from the deleted lowering of C++ to C's
  AST. Nothing creates them, but the walker, prepass, debug frames and
  `CodegenContext::call_destination` handle them. Guess -60 to -100.
- `vcc_catch`, the hook for the removed `ast_builder_try`: only `test/eh/catch_scope.c` uses
  it. Guess -230.
- Single functions: `task_spawn`, `task_stats_get`, `codegen_diagnostic_report` and others.
- `src/build/vtest-failed/vir-equiv-O0.txt`: a test log committed by mistake.

## 3. C declaration replay

`frontend/c/replay.cpp` (4,361) and `declaration-coverage.cpp` (114) replay a header's
declarations from a cache instead of analysing them: a second way to answer "what does this
header declare". It is off unless `VCC_DR` is set (confirmed). `quality/MEASURE-replay.md`
recommends removal: the kernel takes 4.3 % fewer instructions with it but no less time, for
514 MB; PostgreSQL gains about 6 % time. `PLAN-quality.md` leaves the decision open.
The test `c2y-cache-replay` and parts of `suite-contracts` and `suite-tail-controls` go too.

## 4. C header cache and declaration snapshots

`frontend/pp/header-cache-*.cpp`, `header-skip.cpp` and `driver/declaration-cache.cpp` keep
a header's tokens and declarations for the next unit of the same process. Only `--batch`
and `vtest` have a next unit.

| | With | Without |
|---|---:|---:|
| One unit, 6 headers (mine) | 547.8 M | 381.0 M |
| One unit, 6 headers (subagent) | 207.3 M | 142.6 M |
| sqlite (subagent) | 11,007 M | 10,993 M |
| 40 units in one batch (subagent) | 360 M | 594 M |

User instructions; my vcc is a `-O0` build, so compare the ratio only. The kernel batch was
not measured. First step: off outside `--batch`, a change of a few lines that makes every
normal compile cheaper. Then decide whether a faster `--batch` is worth 3,400 lines.

## 5. One answer table

`ppdata.inc`, `ppdata-x86.inc` and `ppdata-win64.inc` hold about 2,400 to 2,500 `__has_*`
rows each, 3,441 distinct, none with two values (confirmed). One table with a target mask
saves 3,856 rows; attribute names (~-1,300) and predefined macros (up to ~-2,500) are
guesses. C++ has two more sets, one for `-E` and one for compiling, which disagree on 1,021
of 3,611 queries on x86-64 and 875 on arm64 (subagent). That disagreement is the real
reason to do this. `__is_target_arch` compares with aarch64 only, which is a bug.

## 6. VEX from SSE

99 of 132 VEX rows in `arch/x64/as` can be derived from the SSE row (`x64_vex_derive`
already does it for others): -792 counted by the subagent. The bytes were not compared:
`vtest suite vas-obj` must stay identical.

## 7. May the selected function be used here

- **Question.** A function or member has been chosen: is it accessible ([class.access]/4),
  deleted ([dcl.fct.def.delete]/2), is a temporary's destructor usable ([class.temporary])?
- **Today.** Of 24 access checks, 16 are the same test and the same text, 7 to 13 lines
  each. `member_access_allowed` (`sema/declaration/enumeration.cpp`) already is the shared
  function, and only two callers use it.
- **Against clang**, 458 programs (kinds of use times properties). vcc accepts a private or
  protected `operator new` or `operator delete` (4), a temporary argument whose destructor is
  private, protected or deleted (3), and a conversion function whose `enable_if` is false (5,
  one more refused).
- **Change.** Give it the naming class as an argument and call it from the 16 places: about
  -150. Five checks follow other rules and stay (base clauses, two in `decl-specifier` and
  `id-expression`, one in `simple-declaration`). The omissions need new calls, a few lines.

### Repeated errors, refusals and rules

| | Distinct | Uses | Lines beyond the first use |
|---|---:|---:|---:|
| Errors and refusals | 3,063 | 3,484 | 1,124 in `sema` (188 texts repeated) |
| Quoted rules in comments | 2,251 | 2,493 | not counted |
| Paragraphs cited | 1,510 | 6,378 | 963 cited in several functions |

- Sharing texts alone is a weak lever: the reports take 10,633 lines, and only 1,124 of
  them are repeats. "Not implemented" texts are nearly all unique (52 of 1,730 repeated).
- The repeated texts do show where a rule is applied by hand:
  - access (17 functions), part of this step;
  - one name, two kinds of entity, [basic.scope.declarative]/4 (7): 9 below;
  - a qualified declarator-id that names no member, [dcl.meaning]/1 (5): 9 below;
  - a name found in two namespaces, [namespace.udir] (7) and [namespace.qual] (5): belongs in
    the lookup's result. Guess -50 to -100.
- The most cited paragraphs are mostly general rules ([class.mem]/6, [temp.inst]/2), where
  many functions citing one is right.

## 8. Attributes

22 attributes on 33 kinds of declaration: 164 of 726 differ from clang, 139 as "not
implemented" and 25 wrongly accepted. Variable templates (13), bit-fields (10) and
specializations (8) lead by kind, `constructor` (29), `aligned` (24) and `weak` (22) by
attribute.

About 330 lines can go: two functions that copy one attribute structure into another (71),
the per-kind lists of what is allowed (`declare_with_initializer`, `member_declarator`,
`class_definition_body`, `special_member_declarator`, two specialization functions), and the
per-kind writes to the entity. One table (attribute, what it may apply to) and one function
that applies it are about 110 lines. Net about -200. Do it before 9.

## 9. What does this declarator declare (step E, wider)

`declare` (1,092 lines) already finds the earlier declaration, checks that the two agree,
merges them or makes the entity. The other paths do parts of that again:

| Repeated | Where | Lines | Net |
|---|---|---:|---:|
| Agreement with the earlier declaration: type, return type, `constexpr`, exceptions, one definition | `declare_in_block_with_linkage`, `member_redeclaration`, `static_member_definition`, `special_member_definition` | 181 | -110 |
| Finding, checking and making a friend function | `friend_function`, 935-1096 | 162 | -100 |
| The `DeclaredName` record, field by field | 13 copies in 12 functions | 121 | -75 |
| Finding a block function's earlier declaration | `declare_in_block_with_linkage` | 138 | -60 |
| A definition that renames the template parameters | `function_template_definition`, `define_member_template_of` | 157 | -60 |
| A loop for the overload with the same parameters, though `overload_with_parameters` exists | ~25 loops, about half of them in declarators | 172 | -50 |

Against clang:

- 39 of 306 redeclaration pairs are wrongly accepted (`RESEARCH-one-path.md`).
- 53 of 855 specifier and declaration combinations differ, 43 wrongly accepted; 23 of those
  are members of class templates defined outside the class, unchecked until instantiated.
- A bug found on the way: `template<class T> struct X{int f(int)&& {return 0;}};
  int g(X<int> x){return x.f(1);}` is accepted.

The rest of the 8,048 lines does not repeat: checks of the syntactic form, templates (their
own equivalence rules, [temp.over.link]/6), using-declarations, and members of templates.

First steps, each a commit that stands alone: the `DeclaredName` function, the loops, then
`merge_declaration(previous, new)` moved out of `declare` and called from the four functions
of the first row. Friends last. Stop when a step does not remove lines.

## 10. Explicit specialization and instantiation

Nine functions, 2,095 lines. Of 338 programs 47 differ: 25 not implemented (mostly the
visibility attribute, so 8 helps), 15 wrongly accepted, 7 refused.

- `explicit_specialization`, `named_specialization` and `member_explicit_instantiation`
  each analyse the declarator in place: save the state, read specifiers and declarator,
  look for default arguments, restore (64 + 64 + 53 lines). One function: about -100.
- `explicit_specialization` searches the specialized member itself (51 lines) beside
  `explicit_instantiation_target` (31): about -40. They differ: one compares a constructor's
  parameters, the other its whole type.
- The "extraneous `template<>`" check is written five times in one function, the loop over
  leading attributes five times in four, and `class_explicit_instantiation` searches by hand what
  `explicit_specialization(template, arguments)` finds: about -60.

It depends on 8 for the attributes, but not on 9.

## 11. Is it constant, and what are its bytes

**11a, the verdict.** The emitter walks the initializer to decide whether it is constant
(`constant_initializer`, `address_constant`, `static_lvalue`), walks it again to see whether
it needs run-time code (`needs_run_time`), and then builds the bytes, which can fail too.
[basic.start.static]/2 has one answer: the bytes can be built, or they cannot.

A temporary probe compared the walk with the builder (first on the initializer, then on the
evaluator's value, as `raw_object` does) at each variable definition:

| Input | Initializers | Walk and builder disagree |
|---|---:|---:|
| clang's C++ tests, the standard's examples, our tests | ~20,600 | 30 |
| OpenTTD, 66 of 525 files | ~347,000 | 3 |

- In 32 of the 33 the builder has the bytes and the walk says "run time" or refuses. The
  last one is the other way round (`SemaCXX/warn-global-constructors.cpp`).
- `constant_initializer` with its helpers and `needs_run_time` are about 320 lines. A
  remembered result per variable is about 50, as eight places ask. Net about -250.
- 8 initializers were refused by walk and builder alike. These stay refused; the evaluator
  has to learn them (`bool x = &object != nullptr;`, `&array[3] - &array[1]`).
- Check the thread wrappers: they ask before the variable is emitted.

**11b, the tree between.** The evaluator's value becomes a tree (627 lines) and the tree
bytes (664). This is less removable than it looks. A variable's `definition` is that tree,
and the evaluator reads it when another expression uses the variable. In about 90 cases the
builder has bytes and the evaluator no value. Guess -300 to -600, after the value itself is
stored with the variable, which costs memory on header tables. Not recommended now.

## 12. Refusals no test reaches

`sema` has 1,740 places that say "not implemented", and 965 are reached by none of the
programs above. The largest groups are [ext.gnu] (77), [ext.clang] (38), [temp.variadic]
(33), [class.friend] (26) and [temp.dep.constexpr] (25). Never reached is not proof of
unreachable: some guard against a miscompile. Decide them function by function during 7 to
11, not as a step of its own.

Apart from refusals the front end has little unused code: 92 % of `sema`'s lines run, and
functions that never run add up to 462 lines, chiefly matrix types and Microsoft extensions.

## 13. C through the shared VIR library

`PLAN-cxx-vir.md` CV9. The walker (10,560), `codegen/vir/lower-*.cpp` (10,870), the pre-IR
and most of `codegen/opt/` go; a new C emitter is 8,000 to 11,000 lines by comparison with
C++'s 16,952. Step 1 makes it smaller. Removing the pre-IR alone would be -1,500 to
-2,000 (guess), but makes C's `-O0` code worse.

It also ends a difference between the languages. For C, `a/7` is a multiplication and a
switch over constants a table; for C++ they are a division and a jump table (subagent,
x86-64 `-O2`), because those recipes live in the C walker. Moving them to VIR is worth doing
for speed before CV9; it saves about no lines.

More radical still: compile C with the C++ front end (about 76,000 lines in question). K&R
definitions, variable-length arrays, C's conversions and warnings, and kernel parity make it
no recommendation now.

## Examined and rejected

| What | Why |
|---|---|
| Copied code anywhere in `src/` | The largest clone is 49 lines |
| One initialization, many contexts | 64 of 2,600 programs differ, 43 by one missing feature: one path already |
| Closure captures | 99 of 1,500 differ, nearly all by three missing features; the functions have distinct jobs |
| Walks over base classes | Small shared helpers, under 100 lines to gain |
| Virtual table layout | Contents and offsets are separate questions, Microsoft's is another ABI; read in part |
| Argument classification, C and C++ | One question, but two type systems; -200 to -400 at high risk, part of 13 |
| The two inliners | C has no VIR for its callees when it decides; about -700 after 13 |
| Loop unrolling (3), load passes (3), if-conversion | Different transformations; judged by their headers |
| arm64 against x86-64 lowerings | Same outline, different rules; 40-60 lines for inline assembly |
| ELF, PE and Mach-O linkers and object writers | Different formats and rules |
| arm64's printer beside its encoder | -50 to -100 |
| `vir/parse.cpp`, `vir/interpret.cpp`, the synthetic target, `frontend/cplusplus/dump/` | Not in the product, but tests use them |
| `syntax-views.inc`, 2,181 lines of unused views | The grammar check reads them |
| Generated tables with one field per line (~-1,600) and the x86 rows' layout (~-1,700) | Layout, not logic |

## Not examined

Bytes after 6; the kernel batch and large C projects for 4; `va_arg`, atomics, vector
conversions and `_BitInt` between C and C++; prologues and switch lowering between the CPUs;
the linkers' symbol resolution and section folding in depth; Windows (paused); `vtest` and
the tools (57,000 lines). Clang comparisons were C++20 only.

## Recommended order

1. Steps 1 and 2: about -4,000 lines, checked by identical objects.
2. Step 4's first half: the header cache off outside `--batch`.
3. The owner decides on 3 and on the rest of 4: -7,900 together.
4. Steps 5 and 6, independent of everything else.
5. Step 13 as its own project. (7 to 11a are done; 11b is not worth doing.)
