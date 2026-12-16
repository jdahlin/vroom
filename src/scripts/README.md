# scripts: remaining harnesses and tooling

Most tests are suites and checks of `vtest` (`../bin/vtest/`), run by CTest from `../tests.cmake`. What is left here is driven by hand or not ported yet; run it from the repository root.

| Files | What |
|---|---|
| `vcc-ctests.py`, `ctests_lib.py`, `test-vcc-ctests.py` | the C test runner and its tests |
| `vcc-diff.py`, `vcc-sema.py` | preprocessor and front-end comparison with clang |
| `vcc-builtins.py`, `vcc-f80.sh`, `vlink-macho.py` | builtin tables, x87 folding, the Mach-O linker |
| `cxx-pp.py`, `cxx-parse.py`, `cxx-sema-snapshot.py`, `cxx-spec.py`, `itanium-abi.py`, `clangdiag.py` | C++ front end comparisons and reference material |
| `kbuild.py`, `boot-test.py` | build and boot the Linux kernel |
| `msvc-*`, `cxx-mangle-msvc.ps1` | the MSVC target, on a Windows VM |
| `fetch-testsuites.sh` | external suites, into `work/testsuites` |
| `*.baseline`, `*.passing`, `cxx-lint-baseline.json`, `data/` | expected results read by `vtest` checks and suites |
| [env/](env/) | kernel configs, the Linux container and the macOS environment |
