# Options without effect

`v++` accepts these options so that existing builds keep working. It gives a warning that says what you don't get. If a build turns warnings into errors, see [`-Qunused-arguments`](unused-arguments.md).

| Option | What you don't get |
| --- | --- |
| `-fsanitize=address`, and all others except [`array-bounds`](sanitize.md) | checks while the program runs |
| `-fopenmp` | OpenMP: the pragmas are ignored, so the program runs in one thread |
| `-fprofile-generate`, `-fprofile-use` | optimization that uses a profile |
| `--coverage`, `-fprofile-arcs`, `-ftest-coverage`, `-fcoverage-mapping` | a report of which lines ran |
| `-pg`, `-fxray-instrument` | counts and times of calls |
| `-ftrapv` | a stop at signed overflow |
| `-fstack-clash-protection` | checks of large stack frames |
| `-fzero-call-used-regs` | registers cleared at return |
| `-mbranch-protection` | protected branches on arm64 |
| `-fcommon` | C variables that several files define |
| `-gsplit-dwarf`, `-gz` | separate or compressed debug information |
| `-fdebug-prefix-map` | other paths in debug information |
| `-ftime-trace` | a file that shows where compile time went |
| `-save-temps` | the files between the steps |
| `-emit-llvm` | LLVM's code, which vroom doesn't use |
| `-ivfsoverlay` | files read from other places |
| `-fsignaling-nans` | signaling NaNs that stay so |
| `-frandomize-layout-seed` | structures in random order |
| `-fsplit-stack` | a stack that grows in pieces |
| `-Rpass`, `-fsave-optimization-record` | a report of what the optimizer did |
| `--serialize-diagnostics` | messages in clang's binary format |

For a sanitizer, coverage, or a profile, build with clang or GCC.

## Options that are ignored without a warning

Some options make no difference to a program that `v++` compiles, so it says nothing about them. `-pipe`, `-fintegrated-as`, `-fuse-ld`, `-rtlib`, `-unwindlib`, and `-m64` are examples. `-fmodules` is another: headers are read as text.

Many optimization options that only GCC has, such as `-funroll-all-loops`, give a warning called `-Wignored-optimization-argument`.
