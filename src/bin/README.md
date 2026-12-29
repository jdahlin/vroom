# bin: the programs

One directory per program's `main`.

| Path | What |
|---|---|
| [v++/](v++/) | the compiler driver |
| [v++2/](v++2/) | `vcc2` and `v++2`: clang and clang++ on the library ([vroom](../vroom/README.md)) |
| [vasm/](vasm/) | the assembler alone |
| [vbuild/](vbuild/) | drop-in `ninja` ([PLAN-build](../../doc/PLAN-build.md)) |
| [vtest/](vtest/) | the test runner ([TESTING](../../doc/TESTING.md)) |
| [virtest/](virtest/) | VIR parser, verifier and pass tool |
| [viralloc/](viralloc/) | VIR's register allocator on a synthetic target |
| [lextest/](lextest/) | lexer tests |
