# diag: diagnostics

Diagnostic records, the text styles (vcc, clang, narrated), JSON, SARIF and HTML output, and fix-its. Both front ends use it. Ids are generated into `diagnostic-ids.inc` by `vtest --gen diagids`; C++ diagnostics all have the id `vcc_diag` so far, and no spans or fix-its. Pages for `--explain`: `doc/diag/`. Tests: `vtest diag`, `explain`, `onboarding`.

Rules:

- What tools parse is fixed: the first line `file:line:col: level: text [-Wflag]`, clang's `-W` names and groups, the exit status and clang's `-fdiagnostics-*` flags. Text, snippet, notes and follow-on errors may be better than clang's.
- Clang is the measuring point: the same error at the same place, or a better one with a reason. A different text is a choice that a snapshot shows.
- No cost without an error: records are built on the error path only.
