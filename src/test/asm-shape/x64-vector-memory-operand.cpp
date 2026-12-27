/* Vectors of 16 bytes as memory operands: a constant, and a load that is known to be aligned, are
 * read by the instruction that uses them.
 *
 * Why: a constant splat was a load of 8 bytes and an unpack, two instructions and a register for
 * what clang has in the operand (`pand .LCPI0_0(%rip), %xmm0`), in every loop of Skia's vectors.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: constant: paddw\s+\.LCPV\d+_\d+\(%rip\), %xmm0
 * NO-MATCH: constant: punpck|movq
 * MATCH: aligned: paddw\s+0?\(%rsi\), %xmm0
 * MATCH: floats: divps\s+0?\(%rsi\), %xmm0
 * MATCH: swapped: mulps\s+0?\(%rdi\), %xmm\d
 * MATCH: aligned_class: addps\s+0?\(%r[ds]i\), %xmm0
 * MATCH: first_of_two: movups\s+0?\(%rdi\), %xmm\d
 *
 * A constant that is used twice stays in a register, whole from memory.
 * MATCH: constant_twice: movups\s+\.LCPV\d+_\d+\(%rip\), %xmm
 * NO-MATCH: constant_twice: punpck
 *
 * Never: SSE's operands trap on an address that is not a multiple of 16.
 * MATCH: packed: movups\s+0?\(%rsi\), %xmm
 * NO-MATCH: packed: addps\s+0?\(
 * MATCH: by_pieces: movups\s+0?\(%rsi\), %xmm
 * NO-MATCH: by_pieces: addps\s+0?\(
 *
 * Never: a typedef-name with a lower alignment makes `*p` one, however p was copied.
 * MATCH: lowered: movups\s+0?\(%rdi\), %xmm
 * NO-MATCH: lowered: paddq\s+\d*\(
 * MATCH: lowered_auto: movups\s+16\(%rdi\), %xmm
 * NO-MATCH: lowered_auto: paddq\s+\d*\(
 * NO-MATCH: lowered_reference: paddq\s+\d*\(
 *
 * A parameter in memory that nothing reads is not loaded.
 * NO-MATCH: unread: \(%rsp\)
 */
typedef unsigned short S8 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));
typedef long long L2 __attribute__((vector_size(16)));
typedef long long L2_u __attribute__((vector_size(16), aligned(1)));
struct Held {
    F4 v;
};
struct __attribute__((packed)) Packed {
    F4 v;
};
struct Plain {
    float v[4];
};
extern "C" {
S8 constant(S8 x) { return x + 129; }
S8 constant_twice(S8 x, S8 y) { return (x + 129) * (y ^ 129); }
void aligned(S8 *a, const S8 *b) { *a = *a + *b; }
void floats(F4 *a, const F4 *b) { *a = *a / *b; }
F4 swapped(const F4 *a, F4 b) { return *a * b; }
F4 first_of_two(const F4 *a, F4 b) { return *a - b; }
F4 aligned_class(F4 a, const Held *b) { return a + b->v; }
void packed(F4 *a, const Packed *b) { *a = *a + b->v; }
F4 by_pieces(F4 a, int, const Plain *b)
{
    F4 v;
    __builtin_memcpy(&v, b, 16);
    return a + v;
}
L2 lowered(const L2_u *p, L2 a) { return a + *p; }
L2 lowered_auto(const L2_u *p, L2 a) { auto q = p; return a + q[1]; }
L2 lowered_reference(const L2_u *p, L2 a) { const auto &q = *p; return a + q; }
int unread(int a, int, int, int, int, int, int, int) { return a; }
}
