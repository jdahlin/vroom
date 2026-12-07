// -fstrict-aliasing: zlib 1.4's deflate_slow, reduced: a 16-bit store to s->head[i] between
// loads of s->strstart and s->ins_h.  An unsigned short store does not write an unsigned int
// (clang's default), so neither field is loaded again after it: the loads carry alias tags
// (SPEC-vir.md 7.2) and the simplifier's load forwarding (vir/pass/simplify/load-forwarding.cpp) skips
// a store of another tag.  With -fno-strict-aliasing every tag is 0 and the store may write
// s->strstart: it is loaded again.
// ROW: none
// STAGE: simplify
// WITHOUT: -fno-strict-aliasing
// COUNT: insert: = load\.4u: 2
// CHECK: insert: load\.4u v\d+ align 8
struct state {
    unsigned strstart;
    unsigned short *head;
    unsigned ins_h;
    unsigned short *prev;
};

unsigned insert(struct state *s, int n)
{
    unsigned sum = 0;

    for (int i = 0; i < n; i++) {
        s->head[s->ins_h] = (unsigned short)s->strstart;
        sum += s->strstart + s->ins_h;
        s->prev[i] = 7;
    }
    return sum;
}
