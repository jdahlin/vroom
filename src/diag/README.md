# diag: diagnostics

Diagnostic records, the text styles (vcc, clang, narrated), JSON, SARIF and HTML output, and fix-its. Both front ends use it, through `include/diag/diag.h` (namespace `diag`).

- `diag::Engine` (`engine.cpp`) is a unit's diagnostics; `pp::diagnostics(p)` is the one of a preprocessed unit.
- `diag::SourceMap` is what the engine asks about a location: its file, line and presumed place, whether it is in a system header, the end of its token, and the macro it came from. The owner of the locations fills it in (`frontend/pp/source-map.cpp`); the module itself knows nothing of the preprocessor (`vtest --check layering`).

- How severe a warning is, for C, C++ and the preprocessor: `warning-policy.cpp`. A diagnostic says what it is by itself (`diag::Nature`: `warning_of("unused-value")`, `extension_of("gnu-empty-struct")`, `default_error_of("int-conversion")`); `diagnostic-groups.h`, clang's table of groups, says which options and pragmas reach it. No call names the groups that its own is in.
- The pragmas in effect at a place are found twice: by location in the engine (`warning-state.cpp`: C and the preprocessor, which report as they read) and by token in the C++ front end, which analyses a function body after the pragmas behind it were read. What a pragma then does to a diagnostic is `diag::pragma_severity` for both.
- `-ferror-limit=` is the engine's, in `record_emit`.

Ids are generated into `diagnostic-ids.h` by `vtest --gen diagids`; C++ diagnostics all have the id `vcc_diag` so far, and no spans or fix-its. Pages for `--explain`: `doc/diag/`. Tests: `vtest diag`, `explain`, `onboarding`.

Rules:

- What tools parse is fixed: the first line `file:line:col: level: text [-Wflag]`, clang's `-W` names and groups, the exit status and clang's `-fdiagnostics-*` flags. Text, snippet, notes and follow-on errors may be better than clang's.
- Clang is the measuring point: the same error at the same place, or a better one with a reason. A different text is a choice that a snapshot shows.
- No cost without an error: records are built on the error path only.
