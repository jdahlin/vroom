# Evidence for the code generation plan

What eight agents found for [PLAN-codegen-rewrite.md](../PLAN-codegen-rewrite.md) on 2027-01-02.  It is kept so that a reviewer can
check the plan's numbers, and goes when the plan is done.

| File | What |
|---|---|
| [01-ftlc-codegen.md](01-ftlc-codegen.md) | FTLC's back end: IR, passes, allocation, encoding, linking, threads |
| [02-ftlc-frontend-handover.md](02-ftlc-frontend-handover.md) | What FTLC's front end hands over, ours beside it, and many units as one |
| [03-clang-gcc-msvc-passes.md](03-clang-gcc-msvc-passes.md) | The passes of clang, GCC and MSVC: order, time, worth; ours mapped to LLVM's |
| [04-our-history.md](04-our-history.md) | What was tried here, what it cost and what came of it |
| [05-miscompiles-and-types.md](05-miscompiles-and-types.md) | Miscompiles by origin and cause, and what would have stopped them |
| [05-miscompiles-table.md](05-miscompiles-table.md) | All 263 entries of the log, and 2 of #2406 |
| [06-instruction-descriptions.md](06-instruction-descriptions.md) | Names compared, instruction tables and encoders |
| [07-targets.md](07-targets.md) | x86-64, arm64 with #2406, WebAssembly |
| [08-our-backend-today.md](08-our-backend-today.md) | Our back end, measured, `-O0` in most detail |

**How to read them.**  MEASURED was run for the file, RECORDED is what a commit or document says, INFERRED is a conclusion.  Costs are
user instructions; G is 10^9.  "2g" is `v++` of `claude/optimizer-2g-efa990` at `2410c1f28f`, without #2365; "main" has #2365.  `R/`
is the checkout they were made in.  `R/build/research/` (scripts, raw data, FTLC's source, the `prior/` notes of other branches) is not
in the repository.  The files were written beside each other and not made to agree: where they differ, the plan says which number it uses.
