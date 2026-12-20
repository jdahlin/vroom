# vcc 1.0: first release

**Goal:** vcc is released as a fast C and C++ toolchain that can be used
directly via `CC=vcc`, under the MIT license.  It targets those who want a
faster compiler with modern error messages.  The kernel build is a reference
user, not the product.

**Scope update (2026-12-08):** 1.0 covers C and C++; the C++ front end is the
primary focus.  WebAssembly is removed.  Windows x64 is back (2026-12-17): the MSVC
host build and the x86_64-pc-windows-msvc target run in premerge; the
MinGW-w64 jobs are manual-only.  There is no compile server (vccd is gone;
one may come back on `vbuild`), so G8 is dropped.  The gate criteria for C++, and G5's metric now that every level goes
through VIR, are to be defined.

**Decisions (2026-11-09, round of questions with Johan):**
- Product: vcc as a C and C++ compiler (v++, vasm, vlink; vccd was dropped, see G8).
- Quality bar: TODO.md tiers 1-3 empty (tier 4 may remain as known limitations).
- Language: C up to C23 with GNU extensions, and C++ (standard level to be defined).
- Code: optimized code through VIR (target to be defined).
- Diagnostics: better than clang; clang parity is the floor.
- Platforms: macOS arm64, Linux arm64, cross-compiling mac->Linux, Linux x86-64
  (ELF, SysV), macOS x86-64 (Mach-O), and Windows x64 (MinGW-w64, COFF/PE,
  cross-compiled from Linux; PLAN-win64.md).
- Drop-in: `CC=vcc` is enough.  configure, meson and cmake get through, and
  unknown gcc/clang flags give a warning, not an error.
- vccd: default and transparent.  The shim starts the server itself.
- Speed: published comparison against tcc and clang.
- Distribution: source code, prebuilt tarballs, Homebrew, Debian/apt, container.
- License: MIT.
- Governance: the release is driven by criteria, not dates.  The agents work as
  now.  The gates below are the common goal.

## Gates

The release is done when all gates are green on all platforms the gate
applies to.  Each gate must have a script with a clear green/red result
(see G0; `src/scripts/release-gate.py` is to be written).

| # | Track | Gate (measurable) |
|---|-------|-------------------|
| G0 | Gate rig | `src/scripts/release-gate.py` runs G1-G9 (or reads their latest results) and writes a status table per platform; CI runs it on every platform |
| G1 | Correctness | TODO.md tiers 1-3 empty, no `xfail` left that points there. Csmith and YARPGen differentially against clang: N CPU hours per target and optimization level without a diff |
| G2 | Corpus | The Linux kernel boots Debian to `running`; PostgreSQL `meson test`, SQLite (the TCL tests) and vcc self-built (stage 2 = stage 3; needs vcc's C++ front end since vcc builds as C++ only, 2026-11-27) green; the Debian selection builds and passes its own tests with `CC=vcc` |
| G3 | Drop-in | autoconf, meson and cmake configure with `CC=vcc` for the whole corpus without project patches. Unknown flags give a warning. Flag table against gcc and clang (a vtest suite, to be written; `vcc-driver.py` is gone) |
| G4 | Platforms | G1-G3 run on every target: macOS arm64, Linux arm64, mac->Linux arm64, Linux x86-64, macOS x86-64, Windows x64 (x86_64-pc-windows-msvc under Wine in premerge; x86_64-w64-mingw32 manual-only). ABI tests (`vtest abi`, `vtest cxx-abi`) clang/vcc × caller/callee on every target |
| G5 | Code quality | Run time of optimized code against clang on a fixed benchmark suite, without losing `-O0` compile speed (metric and bound to be defined) |
| G6 | Diagnostics | `vtest diag` without regressions against clang, and a suite of its own with cases where vcc is provably better than clang (spans through macros, fix-its, explanations) |
| G7 | Speed | `src/scripts/` publishes compile time per TU and for whole projects: vcc against tcc and clang -O0 (vcc -O0) and against clang -O1 (vcc -O1), cold in its own process. The numbers are in the README |
| G8 | ~~vccd as default~~ | Dropped: there is no compile server (removed before 1.0). Was: TODO.md tier 2 empty. Autostart, version check between shim and server, fallback to a plain process if vccd is missing or crashes. `vccd-test.py` + `vtest stress --vccd` run for hours; works in CI and containers |
| G9 | Packaging | A tag yields via CI: source tarball, binary tarballs per platform, Homebrew formula, .deb, container image. README, LICENSE (MIT) and THIRD-PARTY with origin and license for the clang tables (`ppdata*.inc`, `src/third_party/clang-builtins/`), gcc c-torture and tcc tests2 |

## Order

The order follows dependencies, not dates.  Tracks that do not touch the
same files can run in parallel.

1. **G0 gate rig and CI.**  It makes status visible to all agents.  First
   the existing test scripts are collected, then new gates are added as they
   exist.
2. **G9 legal.**  LICENSE, THIRD-PARTY and a check that generated tables and
   imported test suites may be distributed under the MIT project.  It is
   cheap now and expensive later.
3. **G1 tier 1 + differential fuzzing**, in parallel with the **x86-64 backend**
   (`arch/x86_64/`; the directory structure is prepared).
4. **Tier 2** (G8, vccd as default, is dropped).
5. **Tier 3** (front end, C23, driver flags for G3).
6. **G5 code quality**, only when tier 1 is empty.  An optimizer on top of incorrect
   code makes the bugs harder to find.
7. **The Debian selection (G2), G6's own suite and G7's measurements.**
8. **G9 packaging**, and then the tag.

## Open questions

- **Full C23:** `_BitInt` with arbitrary width, `#embed`, `constexpr`: the whole
  standard or clang's level?
- **-O1:** which benchmark suite, and which X in G5?
- **The Debian selection:** which packages and how many?  A fixed list or top N
  by popcon among pure C packages?
- **"Better than clang":** who judges that?  A curated suite or an A/B test
  with users?
- **Name:** "vcc" collides with Microsoft's VCC and the verifier VCC.
- **Gate owners:** should each gate have a responsible session?
- **Csmith/YARPGen:** how many CPU hours is N?

## Status

G5 and G7 are open.  The optimizer now works on VIR; its status is in
PLAN-vir.md and OPTIMIZATION.md.

### 2026-11-22 builtin correctness and target coverage (G1 and G4)

The builtin coverage ledger tracks 14,690 spellings across the current
Arm64 and x86-64 Linux, Darwin and MinGW profiles as applicable. Thirty
fixed-signature integer builtins share registrations between C and C++.
The reader generates those registrations and 13 target-specific C
registrations from the pinned inputs. Generated C stubs identify other
raw builtin spellings on their respective architectures.
Independent constant and execution tests pass at `-O0` through `-O3`
in C on AArch64 and x86-64 Linux and in C++ on AArch64 Linux. The C
tests also emit a MinGW object. C and C++ reject all 60 wrong-arity
cases generated from the shared table. The rest of the per-spelling
rejection, execution and ABI matrix remains open in
[the builtin plan](PLAN-builtins.md).

### Status 2026-11-14: G3/G4, x86-64 dynamic executables

The ELF linker now reads shared objects and GNU input scripts and links
x86-64 glibc executables with PIE, copy relocations, PLT/GOT, symbol versions
and constructors/destructors. Relocated ELF constants under PIC use
`.data.rel.ro`, including per-object sections and both object/text output.
`vtest vlink-dyn` passes 24/24 with clang and vcc objects; the same
cases pass with a file-by-file linker build. `vtest vlink-opts` passes
66/66 and `vtest pic` passes 76/76. G3/G4 remain open: arm64 dynamic
executables, imported TLS, IFUNC and versioned symbol references remain in
TODO.md.

### Status 2026-11-11: G2/G7, PostgreSQL on Linux

The PostgreSQL harness can now isolate source and build trees on Linux,
prepare the whole command database and check that every compile job really
succeeded before speed is compared.  Fast contract tests run in CI without a
PostgreSQL checkout.  G2 and G7 remain open: the harness alone proves
neither that current main builds PostgreSQL nor that its performance goals
are met.

### Status 2026-11-11: G1/G4, semantic follow-up milestone on top of the native stack

Four separate fixes build on the real Git parent `74f6ec4`:
lifetime of declarations after labels, independent nested GNU rank lists,
C90's digraphs/statement scope with mixed cache jobs, and full width in
generic rotations.  No complete C23 record compatibility changes are included.

Unity and file-by-file build: own x86 tests 235/235 with six reference exceptions;
ARM/QEMU 240/240 with one existing xfail; ABI 33/33 per target/build;
diagnostics 225/225.  Kernel sema run/batch 887/887 on both builds.
Full PP parity is 920/920 in cmp/batch both before the change
on the parent and after (unity).  Four targeted unchanged GCC cases pass per target/build;
the C90 oracle runs seven modes and 21 mixed cache jobs.  Five focused runtime tests
pass also at O2/O3.  ASan/UBSan pass diagnostics, three new runtime tests and
the C90 matrix on both Linux targets.  Wasm64 preflight: 191 pass, 39 existing
xfail, 11 reference exceptions; no XPASS markers needed changing.

Nine selected Kefir cases pass all combinations on x86; ARM gives five passes
and four explicit Clang reference rejections (wchar/wide type contract).
This is targeted revalidation, not a new full S4/S5 run.  Artifacts,
bundle with preserved Git history and manifest: `work/results/semantic-stack-74/`.
G1/G4 are still open.

### Status 2026-11-11: G1/G4, rotations over 128 bits

On base `a41361e`, the operand's and the count's full width is kept before modulo
for generic rotations.  GCC's unchanged `builtin-stdc-rotate-1.c` keeps
`-std=c11`; its 510-bit part runs only on x86 (ARM advertises max 128).
Targeted verification: unity/separate-file build, O0/O2/O3 with types, side effects and
large counts, plus semantics run/batch.  Result:
`work/results/stdc-rotate/validation.json`.  Clang's limitation for dynamic
rotations over 128 bits is documented separately; it is not a pass.
The whole of S4 has not been rerun and G1/G4 are still open.

### Status 2026-11-11: G1/G4, lifetime of declarations after labels

At `a41361e`, the front end's synthetic scope around declarations after
labels is fixed.  This eliminates overlapping live ARM stack slots and
premature cleanup also on x86.  Kefir std_attributes18 passes all four
combinations on both Linux targets and builds; own suites, sema and diag
are green with existing exceptions.  See `TEST.plan` S5b and
`work/arm-computed-goto/` for delimited results.  G1/G4 remain open.

### Status 2026-11-11: G1/G4, combined native stack on top of 1c5b5d1

Seven separate native fixes have been combined and validated at the exact
stack top `1c5b5d1`.  Unity/file-by-file: own Linux suites x86 232/232 and ARM
237/237 with existing reference exceptions/xfail, ABI 33/33 and atomics 3/3.
PP parity cmp/batch is 920/920; sema run/batch 887/887 on both builds.
Six focused Kefir cases pass all four combinations on x86;
ARM's three active cases pass while two Clang rejections and the x86 guard
are reported separately.  ExtInt and alloca edge cases and GCC pr113596 are green;
the earlier x86 assertion failure for wide strings is now fixed.  See `TEST.plan`
S5b and `work/native-stack64/` for exact evidence and remaining limits.
No full Kefir/GCC gate or further platform coverage is claimed;
G1/G4 are still open.

### Status 2026-11-11: G1/G4, lifetime of inlined alloca

At base `103cdee`, the stack is restored at the inlined function's common
return point on Linux x86/ARM, after the arguments are evaluated.  The caller's VLA
save points are not changed by the inlined function's alloca.  GCC's unchanged
`gcc.dg/pr113596.c` keeps `-O2`; the regression covers nested inlining,
early returns and live VLA/alloca in the caller, also at `-O0`.
Results from unity/separate-file build, own run suites and semantics run/batch:
`work/results/pr113596/validation.json`.  The whole of S4 has not been rerun;
G1/G4 and other targets remain separate open gates.

### Status 2026-11-11: G1/G4, object size on Linux

At base `9d022c3`, the object size analysis distinguishes declared subobjects from
raw allocation and padding.  `-fstrict-flex-arrays=0..3` is part of the cache identity;
mode 3 keeps the declared minimum size.  `counted_by` on stable pointer fields
uses the current counter in dynamic modes 0-2; volatile bases/fields are left
unknown without a read.  Inlining preserves bounds only for direct, unwritten and
non-aliased pointer parameters with side-effect-free arguments.

Verification covers unity/separate-file build, own run suites on Linux x86-64
followed by ARM64/QEMU, five unchanged GCC cases (`pr101836_1/2/3`, `pr39343`,
`pointer-counted-by-8`), independent strict-flex/volatile/allocation probes and
the kernel's semantics in both process and batch mode.  Exact results and binary hashes:
`work/results/objsize-main-validation.json` and
`work/results/objsize-main-independent/results.json`.
Both builds: ARM 185/185, semantics run/batch 887/887, GCC 5/5 per target;
34 independent configurations gave 102 matching runs (272 commands).
Original x86 run: 179/179 and six skips, of which `branch_far` was a
Clang reference timeout after 60 s, not an approved compiler result.
A separate supplement uses PR37 harness `761142b` and its explicit
300 s contract: 1/1 without skips on both targets with both builds.  Results are saved in
`work/results/objsize-main-branchfar/results.json`.  Original logs are not changed.

Remaining: general flow/alias analysis, transitive inline parameters,
`alloc_size` contracts and dynamic expressions with side effects; unknown bounds
should stay unknown.  The whole S4 corpus and other targets have not been rerun
for this milestone.  Targeted Wasm32/64 probes go 10/10 with one run XFAIL
for `object_size_inline`: the same test gives byte-identical assembly and the
same runtime error with the earlier `main`; the Clang reference passes.  The test
needs Wasm inlining/argument bounds and is not skipped.  G1/G4 are not done.

### Status 2026-11-11: G1, wide BitInt on Linux

Scalar `_BitInt` over 128 bits now has limb-based code generation for
Linux x86-64 and arm64, with the existing fast paths for at most 128 bits
preserved.  The milestone covers integer arithmetic, comparisons, conversion
between integers, bit-fields, generic bit counts, constant expressions and replay.
Vector elements over 128 bits and switch bounds outside the signed 128-bit
representation are explicitly rejected.  Floating-point conversion follows below.
This does not complete C23 or G1.

Validation of the integration at `ae941cb`: unity and separate files,
own x86 tests 184/184 with five reference exceptions and ARM 189/189.  Independent
safety and rejection probes pass 36/36 across both build modes and
targets.  The kernel's sema passes 887/887 individually and in batch for both
build modes.  Wide arithmetic and bit counting pass twelve widths 129-7001,
the constant tests 128 values plus positive/negative contracts, replay eight
translation units on two targets and wide ABI 24 shapes in four directions
per target and build mode (384 runs).  Diagnostics: 220/220 per build mode.
Optimizer rules O0-O3 and register effects with ASan pass.
Full commands and results are in
`work/results/bitint-integration/`.  ARM's Clang 23 lacks native support for
widths over 128; ARM's wide ABI tests use documented C aggregates
as proxy and must not be described as native Clang BitInt parity.

**Reintegration on main `2dc4ea3`:** both build modes pass own
Linux x86 222/222 with six reference exceptions and ARM 227/227 with one run
existing XFAIL.  Full own Wasm64 suite: 180/180, 37 run existing
XFAIL and eleven reference exceptions.  Kernel sema is 887/887 in both run modes and
builds.  Independent BitInt probes are 36/36; today's leaf-frame, cell,
copy and constant check gates pass on both builds.
Runtime conversion to/from floating point is still explicitly
outside this integration.  Exact commands, results and source manifest:
`work/results/bitint-main2dc/`.  The full vendored Linux run corpus
then passes 1942/1942 x86 (130 exceptions) and 1945/1945 ARM/QEMU
(126 exceptions and one existing run XFAIL), without cache reuse.
All of Kefir's 875 runtime pairs have also been run, first on x86, then ARM:
x86 572 approved (+91), 8 vcc failures and 10 signal/timeout; ARM 455 approved,
3 vcc failures and 7 signal/timeout.  No earlier approvals are lost;
reference failures and unsupported are unchanged and do not count as pass.
Binary SHA256 `f2a6f04804de1393357a2b4341059f8bc9cbc30c8b5361808df43f203d6e0b74`.
G1/G2 and the rest of the test plan remain open.


### Status 2026-11-11: G1, padding in BitInt expressions

Compound assignments now normalize the old `_BitInt` value before
shift, division and remainder on both Linux x86-64 and arm64.  The unchanged
Kefir case `bitint_assign_shift1` passes all four Clang/vcc pairings
on both targets.  The regression tests 9-128 bits, dirty padding, sign and
single evaluation of operands.  Unity and separate files and the kernel's
sema 887/887 individually and in batch are verified for the isolated
fix.  The combined milestone `04209a5` passes 18 unchanged Kefir pairs
with four compiler combinations per Linux target (144 runs), both
build modes, diagnostics 220/220, ABI 32/32 per target and ASan 19/19 per target.
Own ARM tests: 189/189; x86: 183/183 plus a separate approved `branch_far`
with PR37's reviewed 300 s contract (the original 60 s timeout is preserved in
the log).  Five other x86 reference exceptions remain.  Wasm64 goes 148/148 with
31 run XFAIL and ten reference exceptions; focused Wasm32 5/5 with seven XFAIL.
The padding test's Wasm gap is proven with both earlier baselines.
Manifest and final gate: `work/validate-kefir-7eca264/validation.json` and
`final-manifest.json`.  G1 remains open.

### Status 2026-11-11: x86 function targets, SSE4 and math
G1/G2 have a coherent x86 feature model without LLVM at run time:
CPU/native, function attributes, inlining, SSE4 string operations and interrupt.
AVX ABI for wide vectors and records is diagnosed until the transport exists.
Fast-math lowers sqrt and limited integer powers with preserved evaluation.
Isolated validation on base 0757803: x86 162/162 (five reference/target skips),
ARM64 167/167, ABI 23/23 per target, PP 920/920 and sema 887/887 in both modes.
Feature macros 587/587, attribute/ABI guards 302/302, SSE4 gates 124/124
and GCC pr40470 4/4 pass.  G1/G2 and S4 are still open.
### Status 2026-11-11: atomic whole objects on Linux
Larger atomic records, integers and complex values now use the libatomic ABI
when the built-in 1/2/4/8-byte path is not enough.  Compare-and-swap loops keep
the whole object and the right expected value also with padding and contention.
Pthread tests and atomics regressions pass Linux x86 and ARM in unity,
file-by-file build and ASan/UBSan; kernel sema is 887/887 in both run modes.
The new fast host rig runs in normal and ASan CI.  Atomic vector types
remain in the front end; G1/G2 remain open.

### Status 2026-11-11: object representations and packed bool vectors
`__builtin_bit_cast` has run-time and byte-based constant evaluation with unknown
padding; packed bool vectors have logical elements, bit storage and verified
Linux/Wasm ABI.  Isolated unity/file-by-file validation is 164/164 own x86 tests,
169/169 ARM tests and 32/32 ABI tests per target.  TSan and guard-page tests are
green; see `TEST.plan` S2 for limits and validation.  This moves G1/G2 but
does not close them; separate `nullptr_t` identity remains.

### Status 2026-11-11: external tests on Linux x86-64
ARM64's stack allocation and slots now use 64-bit offsets with checked
overflow handling.  GCC `20031023-{1..4}` compile (4/4); `frame_wide`
runs with 64 KiB under QEMU and compiles with 1 TiB both directly to object
and via assembly text.  Isolated own ARM64 suite: 115/115.  This moves G1/G2
but does not close the gates.

G1 has got measurable baselines from clang's diagnostics tests, GCC's
compile suite and two small run suites.  Failures and crashes remain; see
`TEST.plan` S2, S3 and S5.  G1 and G2 are not done.

### Status 2026-11-09: plan written, no gates built
None of G0-G9 exists as a script yet.  What exists today and becomes parts of
the gates: `vcc-diff.py`, `vcc-sema.py`, `vcc-ctests.py`, `vcc-abi.py`,
`vcc-diag.py`, `vcc-driver.py`, `vccd-test.py`, `vtest stress`,
`src/scripts/pg/`, `vccd-kbuild.sh` + `boot-test.py`.  What is missing: README,
LICENSE, x86-64 backend, wasm backend, -O1, SQLite corpus, Debian selection,
Csmith/YARPGen rig and packaging.

### Status 2026-11-11: G1, promotion of bit-field expressions

Narrow unsigned bit-fields keep their promotion width through assignment,
compound assignment, comma and prefix increment.  `sizeof`/`typeof`,
postfix and explicit casts keep their separate declared type rules.
This fixes two unchanged Kefir contracts on Linux x86-64 and ARM64/QEMU,
all four Clang/vcc pairings.  The regression also tests side effects.
Unity/separate files, sema run/batch 887/887 and own run suites
223/223 x86 and 228/228 ARM respectively are verified; six x86 reference exceptions
and one existing run ARM XFAIL are reported separately.  The whole Kefir suite and
G1/G2 remain.  Evidence: `work/agents/kefir-bitfield/results/evidence.txt`.

### Status 2026-11-11: G1/G2, string prefixes, embed and VLA bounds

A late encoding prefix now governs the whole sequence of adjacent string literals and
preceding escape sequences.  C23's quoted `#embed` searches the working directory
after the includer's directory and before explicit embed directories.  Foldable
array bounds with side effects are evaluated as VLAs instead of dropping the calls.
Four unchanged Kefir cases pass all Clang/vcc combinations on x86;
ARM/QEMU passes embed and VLA, while two string cases are rejected by Clang
because of upstream's signed-wchar assumptions.  Portable string regressions
pass ARM.  Unity/separate files: own x86 224/224 with six reference exceptions,
ARM 229/229 with one existing run XFAIL, diagnostics 224/224 and 40 embed
oracle comparisons.  The kernel's sema 887/887 and full PP parity 920/920
pass both per process and in batch.  G1/G2 remain open.
Frozen source and verification basis: `86c7352`,
`work/results/frontend-milestone-2dc/`.

### Status 2026-11-12: G4 basis, x86-64 through VIR

The opt-in SSA path has a first x86-64 lowering of SysV leaf functions
and SSE2 loops.  `vtest vir-x86` requires real lowering, verifies
the allocation and runs the assembler and own object paths; unity/nonunity and
ASan/UBSan/TSan green.  GCC 1615/1615, TCC 105/105 and own 282/282 go with VIR;
inline has the same five failures with SSA off and on.  This is a new platform basis
for G4, not a closed gate: calls and broader ABI/corpus coverage remain.
Measurements and remaining work are owned by `PLAN-vir.md` V2/V4.

### Status 2026-11-12: G2/G4, real Linux corpora through x86-VIR

TSVC gives 151/151 checksums and all 82 candidates reach x86 machine code;
SQLite builds and speedtest1's hash is clang's, zlib passes self-test and
byte/CRC comparison.  PostgreSQL/psql and CPython are now also compiled
as corpora: 13 of 1504 and four of 334 C jobs respectively are rejected on named
builtin gaps (TODO T13); CPython additionally has link errors, even without VIR.
PostgreSQL's explicitly labeled mixed build gives 81 passed/0 failures/249
skipped tests and does not count as green G2.  No gate is closed by these
subsets.  Coverage, per-function retreats and measurements in PLAN-vir.md.

### Status 2026-11-14: G4, Windows x64 (MinGW-w64)

A seventh target, `x86_64-w64-mingw32`, cross-compiled from Linux by vcc's
own toolchain (PLAN-win64.md WIN0-WIN9): the front end with LLP64 and
clang's MinGW predefines, the Microsoft x64 convention in both code
generators, Windows frames with SEH unwind data, COFF objects byte-identical
to clang -c, vlink writing PE byte-identical to lld, vcc's own runtime
library in place of compiler-rt, DWARF 4.  `src/scripts/vcc-abi.py --target win64`
runs clang/vcc x caller/callee under Wine (28 pass, 3 xfail); the C suites
(2039 tests), zlib, SQLite and FFmpeg's C fallbacks pass under Wine; CI
(`win64.yml`) runs them under Wine and the same programs on windows-2025,
which has not run on GitHub yet.  G4 stays open: G1-G3 are not run per
target.

### Status 2026-11-14: G0/G4, native x86 CI and sanitizer runners

`x86.yml` now gates native x86 object/dispatch/VIR checks and the ASan,
TSan and TSan-vccd jobs alongside arm64 and win64.  Hosted ASan atomic
regressions target native x86-64, where the runner provides libc and
libatomic; the arm64 job retains arm64 coverage.  Verified locally with
an isolated ASan+UBSan build and all three hosted atomic regressions;
`sh -n src/ci-tests.cmake` and `git diff --check` pass.  The PR's arm64, x86,
TSan and TSan-vccd checks passed; the integrated CI run remains required.
G0 and G4 remain open.
