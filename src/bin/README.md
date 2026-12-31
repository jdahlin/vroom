# bin: the programs

One directory per program's `main`.

| Path | What |
|---|---|
| [v++/](v++/) | `vcc` and `v++`: clang and clang++ on the library ([vroom](../vroom/README.md)) |
| [vrustc/](vrustc/) | drop-in `rustc`, for cargo ([PLAN-rust](../../doc/PLAN-rust.md), "cargo") |
| [driver/](driver/) | no program: what `v++` and `vrustc` share of asking the process and writing |
| [vlink/](vlink/) | the linker alone, with the compiler for objects of `-flto`; also `vobjcopy` and `vnm` |
| [vasm/](vasm/) | the assembler alone |
| [vbuild/](vbuild/) | drop-in `ninja`, built with `-DVCC_VBUILD=ON` alone until it uses the library ([PLAN-build](../../doc/PLAN-build.md)) |
| [vtest/](vtest/) | the test runner ([TESTING](../../doc/TESTING.md)) |
| [virtest/](virtest/) | VIR parser, verifier and pass tool |
| [viralloc/](viralloc/) | VIR's register allocator on a synthetic target |
| [lextest/](lextest/) | lexer tests |
