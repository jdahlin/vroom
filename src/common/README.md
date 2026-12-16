# common: shared library

Portable code every tool links: failure path, regions, buffers, vectors, string tables, hashing, soft float, digests. Headers are in `../include/common/`; `common.h` there states the invariants.
Unit tests: `src/test/common/`, run by CTest (`src/unit-tests.cmake`).
