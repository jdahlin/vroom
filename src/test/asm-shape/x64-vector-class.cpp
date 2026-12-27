/* A class of 16 bytes computed as a vector stays in one register through
 * inlined functions that return it by value.
 *
 * Why: Skia's matrix code is skvx::Vec<4, float>, returned as two doubles.
 * Each operator stored its result, read it as two halves, stored those and
 * read them as a vector again, which waits until both stores have reached the
 * cache: SkMatrixPriv::MapRect ran 90 times slower than clang's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: line: mulps\s
 * MATCH: line: addps\s
 * MATCH: line: movups\s+%xmm\d, \(%rdi\)
 * NO-MATCH: line: %rsp|%rax|movsd|movq|pshufd|unpck
 *
 * Returned as two doubles: the high one is taken first, so the low one is no copy.
 * MATCH: sum: pshufd\s+\$238, %xmm0, %xmm1
 * NO-MATCH: sum: %rsp|movaps|movsd
 * MATCH: lane: pshufd\s+\$2, %xmm0, %xmm0
 * NO-MATCH: lane: %rsp
 *
 * Two doubles are joined by one instruction.
 * MATCH: joined: unpcklpd\s+%xmm1, %xmm0
 * NO-MATCH: joined: %rsp|shufpd|xmm1[45]
 *
 * Never: a call that has the object's address may have changed it.
 * MATCH: seen: callq
 * MATCH: seen: \(%rsp\), %xmm
 */
typedef float F4 __attribute__((vector_size(16)));
struct Two {
    float x, y;
};
struct Four {
    Two lo, hi;
};
static inline F4 to(const Four &x)
{
    F4 v;
    __builtin_memcpy(&v, &x, 16);
    return v;
}
static inline Four from(const F4 &v)
{
    Four r;
    __builtin_memcpy(&r, &v, 16);
    return r;
}
static inline Four add(const Four &a, const Four &b)
{
    return from(to(a) + to(b));
}
static inline Four mul(const Four &a, const Four &b)
{
    return from(to(a) * to(b));
}
extern "C" {
void other(Four *);
void line(Four *p, const Four *q)
{
    Four a = *p, b = *q;
    *p = add(mul(a, b), b);
}
Four sum(const Four &a, const Four &b)
{
    return add(a, b);
}
float lane(const Four &a, const Four &b)
{
    return add(a, b).hi.x;
}
F4 joined(Four a)
{
    return to(a);
}
Four seen(const Four &a, const Four &b)
{
    Four r = add(a, b);
    other(&r);
    return add(r, b);
}
}
