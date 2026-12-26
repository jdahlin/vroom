/* A record with an _Atomic member is passed and returned in memory on x86-64
 * System V, whatever its size; an _Atomic scalar is passed as its value.
 *
 * Why: the psABI has no class for _Atomic and clang gives it MEMORY.  vcc
 * classified the member as its value and read another register or stack slot
 * than a caller compiled by clang wrote.  The abi suites have both sides from
 * vcc, which agree with each other either way.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: second: \(%rsp\)
 * NO-TEXT: second: %rsi
 * TEXT: held: \(%rsp\)
 * NO-TEXT: held: %rdi
 * TEXT: element: \(%rsp\)
 * NO-TEXT: element: %edi
 * TEXT: make: \(%rdi\)
 * TEXT: scalar: %edi
 */
extern "C" {
struct mixed { _Atomic(int) a; long t; };
struct outer { struct mixed m[1]; };
struct last { int b; _Atomic(int) s[1]; };
long second(struct mixed s) { return s.t; }
long held(struct outer s) { return s.m[0].t; }
int element(struct last s) { return s.b; }
struct mixed make(int k) { struct mixed s = { 1, 2 }; return s; }
int scalar(_Atomic(int) a) { return a; }
}
