// hoist-loop-loads: the fields of `s` that the loop only reads are loaded once, in front of it
// (zlib's deflate_fast insert loop); the store to another field of the same structure is at a
// disjoint offset.
// ROW: hoist-loop-loads-early
// STAGE: hoist-loop-loads-early
// CHECK: insert: ptradd v0, 8
// CHECK-NEXT: insert: load.4u v\d+ align 4
// CHECK-NEXT: insert: br b1
struct S {
    unsigned h, shift, mask, out;
};
unsigned insert(struct S *s, const unsigned char *p, int n)
{
    unsigned h = s->h;
    do {
        h = ((h << s->shift) ^ *p++) & s->mask;
        s->out = h;
    } while (--n);
    return h;
}
