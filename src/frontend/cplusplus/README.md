# C++ front end

Written against the C++20 draft; cite `[label]/paragraph` ([AGENTS.md](../../../AGENTS.md) says how to fetch it).
A clause's parser is `parser/CLAUSE/NAME.cpp` and its analysis `sema/CLAUSE/NAME.cpp`; a parser file never includes `sema.h` (`vtest --check cxx-layering`).

Preprocessing is [../pp/](../pp/).  There are two analyses: `sema/` (the default) and `sema2/` (`-fsema2`, C++20 and
later), which is to replace it.  What goes away with `sema/` is marked below.

| Path | What |
|---|---|
| [lexer/](lexer/) | tokens of phase 7, literals |
| [parser/](parser/) | the syntax tree, shared by both analyses |
| [sema/](sema/) | the default analysis (goes; the lexer, parser and driver still call seven of its files) |
| [sema2/](sema2/) | the rewritten analysis and its lowering |
| [abi/](abi/) | name mangling and class layout, Itanium and Microsoft (goes) |
| [emit/](emit/) | symbols and data objects (goes) |
| [vir-build/](vir-build/) | function bodies to VIR (goes) |
| [driver/](driver/) | the entry from the compiler driver, prefixes and PCH |
| [dump/](dump/) | developer outputs (`-fcxx-dump=`) |
| [ext/](ext/) | the `__has_*` tables |
| [pragmas/](pragmas/) | pragmas |
| [intro/](intro/) | the texts of the diagnostics |
| [diff/](diff/) | which features each edition has |

Conventions: [PLAN-cxx-spec.md](../../../doc/PLAN-cxx-spec.md).  The switch of analyses:
[PLAN-sema2-migration.md](../../../doc/PLAN-sema2-migration.md).
