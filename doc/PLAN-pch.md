# Precompiled headers with clang's command line

Open steps with an issue: [#2115](https://github.com/jdahlin/vroom/issues/2115).

Status (2026-12-24): a vcc PCH is a *recipe*, not analysed state.  A use checks the
recipe and then reads and analyses the header again, so a build with PCH works but is
no faster.  The two things that made it faster are gone: vccd's workers (2026-12-14)
and a memory image, which never reached the tree.  Sharing a header's analysis was
what `vbuild --shared-prefix` did, until 2026-12-25 ([PLAN-cxx-prefix.md](PLAN-cxx-prefix.md)).

The tests `driver-pch-*` of `src/tests.cmake` cover a header with its own `-isystem` and
one before a module unit.  `src/test/pch` holds cases that no suite reads: either a vtest
suite runs them or the feature goes (#2115).

clang's `.pch` format is neither read nor written.

## What exists

`src/vroom/precompiled-header.cpp`; options in `src/command/clang-options.h`; the calls in
`src/vroom/compile.cpp`.

- **Build**: `-x c-header|c++-header` or `-emit-pch`: the header is analysed
  (`-fsyntax-only`, errors fail the build), and the recipe is written to `-o`
  (default `F.gch`).  `-MD/-MF` gives the inputs, as clang's.  File format:
  text, magic `VCCPCH 1`, the options that must match (language and standard,
  -O level, -fPIC/-fPIE, fast-math), the header's real path, the command
  line's `#define`/`#undef` text, one `input SIZE MTIME PATH` per file the build
  read.
- **Use**: `-include-pch F` (last wins) validates after the whole command
  line is parsed, then puts `#include "HEADER"` before every `-include` (the
  textual meaning: a recipe re-run).  A C++ unit that sema analyses is
  always read so; the old analysis has the header as a prefix.  The header
  means what it did when it was built: the recipe's own `#define`/`#undef`
  text comes before its `#include`, and what the unit's command line adds (its
  `-D`, `-U` and `-imacros`) after it.  A chained build records the same: its
  parent, then its own macros.  Errors with clang's text: missing
  file (2 errors), not a PCH, language differs (`C++20 was disabled in
  precompiled file ... but is currently enabled`), `OptimizationLevel differs`,
  `is pie differs`, fast-math, `definition of macro 'M' differs between the
  precompiled file ... ('1') and the command line ('2')`, and the stale input
  (`file ... has been modified since the precompiled header ... was built`
  with the size or mtime note).  Accepted and ignored: `-ignore-pch`,
  `-fno-validate-pch`, `-fpch-codegen`, `-fpch-debuginfo`,
  `-fpch-instantiate-templates`, `-fno-pch-timestamp`,
  `-fpch-validate-input-files-content`, `-building-pch-with-obj`.
  `-fno-validate-pch` skips the mtime check; sizes are always checked.
- A module unit may begin behind the PCH, as with clang: the header's declarations are in its
  global module fragment, also in its module file.  Behind an `-include` that declares
  something, `module` is an error, as with clang.  The preprocessor knows which tokens are the
  PCH's (`pp::location_is_precompiled`).
- Implicit PCH: the first `-include F` with `F.pch`/`F.gch` beside it uses it
  (one of another compiler is skipped silently, where clang refuses it, and so is one
  beside the F of `-Xclang -include F`, as with clang); a later `-include F` with
  such a file warns `precompiled header '...' was ignored because '-include F' is
  not first '-include'`.  Chained: `-include-pch P` while building writes a
  `parent` block, so the new file includes P's header first.
  `-fpch-validate-input-files-content` stores an XXH3 per input, so a touched
  file with the same bytes passes.  The recipe ends with `end`: a truncated file
  is "not a PCH".
