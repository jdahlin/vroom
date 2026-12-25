# common: shared library

Portable code every tool links: failure path, regions, buffers, vectors, hash tables, string tables, hashing, soft float, digests, the Itanium demangler (`itanium-demangle.h`, for version scripts). Headers are in `../include/common/`; `common.h` there states the invariants.
Unit tests: `src/test/common/`, run by `vtest --tests -R unit-common` (`src/unit-tests.cmake`).
