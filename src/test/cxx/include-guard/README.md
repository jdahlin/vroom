# The multiple-include guard skip

Cases for the C++ preprocessor's multiple-include guard
(`src/frontend/cplusplus/preprocessor/include-directive.cpp`, clang's
MultipleIncludeOpt): each directory is one translation unit, `main.cpp` and
the headers it includes.  ``vtest cxx-include-guard`` preprocesses each with
v++ (`-fcxx-dump=preprocessed`) and compares the text and the diagnostics
(`-Wall -Wextra -Wunused-macros`) with `main.expect` (`clang -E -P`'s, checked in).  A `LINKS` file lists
hard links to make before the run (`NEW EXISTING` per line): git keeps none.
