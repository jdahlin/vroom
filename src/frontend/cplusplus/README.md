# C++ front end

Written against the C++20 draft; cite `[label]/paragraph` ([AGENTS.md](../../../AGENTS.md) says how to fetch it).
A clause's parser is `parser/CLAUSE/NAME.cpp` and its analysis `sema/CLAUSE/NAME.cpp`; a parser file never includes `sema.h` (`vtest --check cxx-layering`).

| Path | What |
|---|---|
| [lexer/](lexer/) | C++ lexing |
| [preprocessor/](preprocessor/) | phase 4 |
| [parser/](parser/) | syntax tree |
| [sema/](sema/) | semantic analysis |
| [sema2/](sema2/) | the semantic rules rewritten (`-fsema2`, [PLAN-sema2](../../../doc/PLAN-sema2.md)) |
| [abi/](abi/) | name mangling |
| [emit/](emit/) | output |
| [vir-build/](vir-build/) | lowering to VIR |
| [driver/](driver/) | the entry from the compiler driver |
| [dump/](dump/) | developer outputs (`-fcxx-dump=`) |
| [ext/](ext/) | extensions |
| [pragmas/](pragmas/) | pragmas |
| [intro/](intro/) | shared basics |
| [diff/](diff/) | comparisons |

Plans: `doc/PLAN-cxx-*.md`.
