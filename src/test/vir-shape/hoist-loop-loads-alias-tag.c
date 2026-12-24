// hoist-loop-loads with alias tags (SPEC-vir.md 7.2): the loop stores 16-bit values through
// `out`, which type-based aliasing keeps from writing the `unsigned` field s->shift, so the
// field is loaded once in front of the loop.  With -fno-strict-aliasing the stores carry tag 0
// and may write it: the load stays in the loop.
// ROW: hoist-loop-loads-early
// STAGE: hoist-loop-loads-early
// WITHOUT: -fno-strict-aliasing
// CHECK: mix: ptradd v0, 4
// CHECK-NEXT: mix: load.4u v\d+ align 4
// CHECK-NEXT: mix: br b1
struct S {
    unsigned h, shift;
};
unsigned mix(struct S *s, unsigned short *out, int n)
{
    unsigned h = s->h;
    do {
        h = (h << s->shift) ^ (unsigned)n;
        *out++ = (unsigned short)h;
    } while (--n);
    return h;
}
