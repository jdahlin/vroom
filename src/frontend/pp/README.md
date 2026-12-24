# pp: the preprocessor

A pull preprocessor over cached token arrays, for C and C++, that expands token for token as clang does. `cxx-token.cpp` joins C tokens into C++'s (`<=>`, `->*`, `<::`, user-defined suffixes). The generated tables (`ppdata*.inc`) come from `tools/gen-ppdata.sh`.

**The header cache.** The first time a header is included, the work is done and what it read is recorded: every macro whose definition or definedness was asked, `__COUNTER__`, pragma state, and each `#include` and `__has_include` lookup with its answer. The next time, if all of that is the same, the recorded tokens and macro changes are replayed. The check covers everything the work read, so the result is the one a run without the cache gives. When the search path differs, each recorded lookup is made again and must give the same answer. The cache helps when one process compiles several files (`v++ --batch`, `vbuild`).

Parity with clang: `src/scripts/vcc-diff.py` (doc/TESTING.md).
