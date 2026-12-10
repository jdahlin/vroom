/* -mno-red-zone: a leaf's locals stay above rsp (kernels, interrupt code: anything may write
 * below rsp there), as clang's: the prologue's subq and the epilogue's movq %rbp, %rsp stay.
 *
 * Why: the red zone (x64-red-zone.c) must not be used under -mno-red-zone.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -mno-red-zone
 * TEXT: leaf: \tsubq\t\$\d+, %rsp
 * TEXT: leaf: \tmovq\t%rbp, %rsp
 */
int leaf(int seed) { return (914237 * (seed + 12345)) - 13; }
