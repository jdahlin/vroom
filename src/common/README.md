# common: shared library

Portable code every tool links: failure path, regions, buffers, vectors, hash tables, string tables, hashing, soft float, digests, zlib's format (`inflate.h`), the Itanium demangler (`itanium-demangle.h`, for version scripts). Headers are in `../include/common/`; `common.h` there states the invariants.
Unit tests: `src/test/common/`, run by `vtest --tests -R unit-common` (`src/unit-tests.cmake`).
`containers-stress-test.c` uses the containers together, in one region and in several threads,
under ASan, UBSan and TSan; a new container or allocator is added to it.
