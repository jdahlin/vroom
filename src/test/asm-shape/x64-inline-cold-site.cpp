/* A call that few calls of its function come to, an arm of a large switch, is inlined only if that is no longer than
 * the call (vir/block-frequency.cpp).  It holds through an always_inline function in the arm: what that calls is
 * decided where it ends up.
 *
 * Why: V8's HeapVisitor::Visit is a switch over 200 kinds of object, each with an always_inline function that calls a
 * loop over its slots.  All the loops were in it: 9,246 instructions, 3,140 with clang.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * COUNT: visit: (?:callq|jmp)\t_ZL5slotsPii: 60
 * NO-MATCH: once: (?:callq|jmp)\t_ZL5slotsPii
 */
void take(int *, int);
int look(int *, int);
static inline void slots(int *p, int n)
{
    for (int i = 0; i < n; i++)
        if (p[i] & 1) {
            if (look(p + i, n) > p[n])
                take(p + i, n);
            else
                take(p, i ^ p[i]);
        }
}
template <int N> __attribute__((always_inline)) inline void arm(int *p)
{
    slots(p + N, N * 2);
}
#define ONE(n) case n: arm<n>(p); break;
#define TEN(n) ONE(n##0) ONE(n##1) ONE(n##2) ONE(n##3) ONE(n##4) ONE(n##5) ONE(n##6) ONE(n##7) ONE(n##8) ONE(n##9)
extern "C" void visit(int kind, int *p)
{
    switch (kind) {
        TEN(1) TEN(2) TEN(3) TEN(4) TEN(5) TEN(6)
    }
}
extern "C" void once(int *p)
{
    arm<3>(p);
}
