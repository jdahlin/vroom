# C++ front end

Written against the C++20 draft; cite `[label]/paragraph` ([AGENTS.md](../../../AGENTS.md) says how to fetch it).
A clause's parser is `parser/CLAUSE/NAME.cpp` and its analysis `sema/rules/CLAUSE/NAME.cpp`; a parser file never includes `sema/` (`vtest --check layering`).

Preprocessing is [../pp/](../pp/).

| Path | What |
|---|---|
| [lexer/](lexer/) | tokens of phase 7, literals |
| [parser/](parser/) | the syntax tree |
| [sema/](sema/) | the semantic analysis and its lowering to VIR |
| [driver/](driver/) | the entry from the compiler driver |
| [dump/](dump/) | developer outputs (`-fcxx-dump=`) |
| [ext/](ext/) | the `__has_*` tables, GNU and clang extensions |
| [pragmas/](pragmas/) | pragmas |
| [intro/](intro/) | the texts of the diagnostics |
| [diff/](diff/) | which features each edition has |

Conventions: [PLAN-cxx-spec.md](../../../doc/PLAN-cxx-spec.md).  What the first analysis did and
this one does not: [PLAN-sema-migration.md](../../../doc/PLAN-sema-migration.md).
