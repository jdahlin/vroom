# vcc 1.0: first release

Open steps with an issue: [#2119](https://github.com/jdahlin/vroom/issues/2119), [#2120](https://github.com/jdahlin/vroom/issues/2120), [#2121](https://github.com/jdahlin/vroom/issues/2121).

**Goal:** vcc is released as a fast C and C++ toolchain that can be used
directly via `CC=vcc`, under the MIT license.  It targets those who want a
faster compiler with modern error messages.  The kernel build is a reference
user, not the product.

**Scope update (2026-12-08):** 1.0 covers C and C++; the C++ front end is the
primary focus.  WebAssembly is removed.  Windows x64 is back (2026-12-17): vcc's
own build with MSVC (`windows.yml`) and its self-hosting for x86_64-pc-windows-msvc (`msvc.yml`)
run in postmerge; the jobs for MinGW-w64 (`win64.yml`) are off.  There is no compile server (vccd is gone;
one may come back on `vbuild`), so G8 is dropped.  The gate criteria for C++, and G5's metric now that every level goes
through VIR, are to be defined.

**Header sharing** (G2). The generic CI suite runs `vbuild --verify-shared` on the boundary
fixtures and grouped C++ run cases. Full project comparisons remain separate from this check.

**Real projects** (G2) are built through vcpkg: a port in `packages/ports/`, run by
`vtest --tests --preset packages`.  A project without a port gets one; there are no
per-project build scripts.

**Decisions (2026-11-09, round of questions with Johan):**
- Product: vcc as a C and C++ compiler (v++, vasm, vlink; vccd was dropped, see G8).
- Quality bar: no open defect of tiers 1-3 (tier 4 may remain as known limitations).  The tiers were
  `TODO.md`'s; its items are issues now, and triage decides which of them count.
- Language: C up to C23 with GNU extensions, and C++ (standard level to be defined).
- Code: optimized code through VIR (target to be defined).
- Diagnostics: better than clang; clang parity is the floor.
- Platforms: macOS arm64, Linux arm64, cross-compiling mac->Linux, Linux x86-64
  (ELF, SysV), macOS x86-64 (Mach-O), and Windows x64 (MinGW-w64, COFF/PE,
  cross-compiled from Linux; PLAN-win64.md).
- Drop-in: `CC=vcc` is enough.  configure, meson and cmake get through, and
  unknown gcc/clang flags give a warning, not an error (a later decision says an error:
  DECISIONS.md, "Open contradictions").
- Speed: published comparison against tcc and clang.
- Distribution: source code, prebuilt tarballs, Homebrew, Debian/apt, container.
- License: MIT.
- Governance: the release is driven by criteria, not dates.  The agents work as
  now.  The gates below are the common goal.

**Proposed 2026-12-24, not decided:** open issues count by
their effect: wrong output, or a valid program or command that fails, as
tier 1; missing features and diagnostics as tier 3; speed, clean-up and style as tier 4.

## Gates

The release is done when all gates are green on all platforms the gate
applies to.  Each gate must have a script with a clear green/red result
(see G0; `src/scripts/release-gate.py` is to be written).

| # | Track | Gate (measurable) |
|---|-------|-------------------|
| G0 | Gate rig | `src/scripts/release-gate.py` runs G1-G9 (or reads their latest results) and writes a status table per platform; CI runs it on every platform |
| G1 | Correctness | No open issue that counts as tier 1-3, no `xfail` left that names one. Csmith and YARPGen differentially against clang: N CPU hours per target and optimization level without a diff |
| G2 | Corpus | The Linux kernel boots Debian to `running`; PostgreSQL `meson test`, SQLite (the TCL tests) and vcc self-built (stage 2 = stage 3; needs vcc's C++ front end since vcc builds as C++ only, 2026-11-27) green; the Debian selection builds and passes its own tests with `CC=vcc` |
| G3 | Drop-in | autoconf, meson and cmake configure with `CC=vcc` for the whole corpus without project patches. Unknown flags give a warning. Flag table against gcc and clang (a vtest suite, to be written; `vcc-driver.py` is gone) |
| G4 | Platforms | G1-G3 run on every target: macOS arm64, Linux arm64, mac->Linux arm64, Linux x86-64, macOS x86-64, Windows x64 (x86_64-pc-windows-msvc; x86_64-w64-mingw32; the CI jobs of both are off today). ABI tests (`vtest abi`, `vtest cxx-abi`) clang/vcc × caller/callee on every target |
| G5 | Code quality | Run time of optimized code against clang on a fixed benchmark suite, without losing `-O0` compile speed (`vtest speed`, [TESTING.md](TESTING.md); its bound is to be defined; the bound set for SQLite's `speedtest1` is 1.05 times clang -O2) |
| G6 | Diagnostics | `vtest diag` without regressions against clang, and a suite of its own with cases where vcc is provably better than clang (spans through macros, fix-its, explanations) |
| G7 | Speed | `src/scripts/` publishes compile time per TU and for whole projects: vcc against tcc and clang -O0 (vcc -O0) and against clang -O1 (vcc -O1), cold in its own process. The numbers are in the README |
| G8 | ~~vccd as default~~ | Dropped: there is no compile server (removed before 1.0). Was: Autostart, version check between shim and server, fallback to a plain process if vccd is missing or crashes. `vccd-test.py` + `vtest stress --vccd` run for hours; works in CI and containers |
| G9 | Packaging | A tag yields via CI: source tarball, binary tarballs per platform, Homebrew formula, .deb, container image. README, LICENSE (MIT) and THIRD-PARTY with origin and license for the clang tables (`ppdata*.h`, `predef-data*.h`, `src/third_party/clang-builtins/`), gcc c-torture and tcc tests2 |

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
- **-O1:** which X in G5 (the suite is `vtest speed`)?
- **The Debian selection:** which packages and how many?  A fixed list or top N
  by popcon among pure C packages?
- **"Better than clang":** who judges that?  A curated suite or an A/B test
  with users?
- **Name:** "vcc" collides with Microsoft's VCC and the verifier VCC.
- **Gate owners:** should each gate have a responsible session?
- **Csmith/YARPGen:** how many CPU hours is N?

## Status (2026-12-24)

No gate is green, and `release-gate.py` (G0) does not exist.  Numbers are from
main at `20d057578a` on x86-64 Linux unless a line says otherwise; arm64, macOS,
Windows and the sanitizer builds were not run for this table.

| Gate | What there is | What is missing |
|---|---|---|
| G0 | `vtest` suites, run by CI per target | the script and its table |
| G1 | the C suites, `cxx-run`, `abi`, `eh`, `diag` and the VIR suites pass, with a few expected failures | the open issues labelled `bug`; no Csmith or YARPGen rig |
| G2 | V8, all 2,079 C++ files by vcc, through `packages/` (2026-12-23) | the kernel (arm64 and x86-64 booted Debian in November 2026), SQLite and a self-build have no recorded result on this commit; no Debian selection |
| G3 | the driver takes clang's command line | the flag table as a suite |
| G4 | postmerge covers x86-64 and arm64 Linux, a musl host, arm64 macOS (`macos.yml`) and a build with MSVC on Windows | G1-G3 on every target |
| G5 | OPTIMIZATION.md: every level goes through VIR | the bound |
| G6 | `vtest diag`: 823 pass | the suite of cases where vcc is better than clang |
| G7 | nothing published | the measurements, against tcc and clang |
| G9 | - | packages, tarballs, the licence review of generated tables |

The largest open question is C++: how much of C++11 to C++17 and of the Windows and
macOS targets 1.0 needs (PLAN-sema-migration.md, "What went with the first analysis").
