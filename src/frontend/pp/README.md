# pp: the preprocessor

A pull preprocessor over cached token arrays, for C and C++, that expands token for token as clang does. `cxx-token.cpp` joins C tokens into C++'s (`<=>`, `->*`, `<::`, user-defined suffixes). The generated tables of `__has_*` answers (`ppdata*.h`) come from `tools/gen-ppdata.sh`, `gen-x86data.sh` and `gen-win64data.sh`; the predefined macros they also write are the driver's (`include/frontend/pp/predef-data*.h`).

**The header cache.** The first time a header is included, the work is done and what it read is recorded: every macro whose definition or definedness was asked, `__COUNTER__`, pragma state, and each `#include` and `__has_include` lookup with its answer. The next time, if all of that is the same, the recorded tokens and macro changes are replayed. The check covers everything the work read, so the result is the one a run without the cache gives. When the search path differs, each recorded lookup is made again and must give the same answer. The cache helps when one process compiles several files (`v++ --batch`, `vbuild`).

**Headers that wait** (`contained.cpp`). `#pragma vroom contains NAMESPACE: NAME...` before an `#include` holds it back until a file of the program has one of the names: as `NAMESPACE::NAME`, or as `NAME` once the namespace is opened by a using-directive or an alias; `*` is all that the namespace has. What a program does not name is never read. It is for our standard library's headers; a name made by `##` is not seen.

Parity with clang: `src/scripts/vcc-diff.py` (doc/TESTING.md).
