// fold-constants: at -O0 a commutative operation's one constant goes second, where the targets
// take an immediate (imull $914237, %eax, %eax), as clang's IR builder orders it; it was first,
// so x86-64 loaded it into a register (llvm-test-suite Adobe-C++ loop_unroll's hash_func2:
// one instruction more per call, three calls per element).
// ROW: fold-constants
// LEVEL: -O0
// STAGE: fold-constants
// CHECK: f: mul v\d+, 914237
// CHECK: f: add v\d+, 7
int f(int seed) { return 914237 * (7 + seed); }
