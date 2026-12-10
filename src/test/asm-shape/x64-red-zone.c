/* A leaf's locals are in System V's red zone, below rsp, as clang's -O0 puts them: no subq in
 * the prologue and no movq %rbp, %rsp in the epilogue.  A function that calls keeps its frame.
 *
 * Why: two instructions per call of every small leaf (llvm-test-suite Adobe-C++ loop_unroll's
 * hash_func2, three calls per element).  -mno-red-zone keeps the frame:
 * x64-no-red-zone.c.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: leaf: \tsubq\t\$\d+, %rsp
 * NO-TEXT: leaf: \tmovq\t%rbp, %rsp
 * TEXT: calls: \tsubq\t\$\d+, %rsp
 */
int leaf(int seed) { return (914237 * (seed + 12345)) - 13; }
int calls(int seed) { return leaf(seed) + 1; }
