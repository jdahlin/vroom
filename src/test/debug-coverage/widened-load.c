// COVER x86_64: a=60
// COVER aarch64: a=60
/* A load that is widened for one use and narrowed again: an unsigned variable that is its
   value is still in that register. */
struct box {
    unsigned *p;
};
static inline unsigned get(struct box *b)
{
    return b->p[1];
}
unsigned f(struct box b, char *c)
{
    unsigned a = get(&b);
    *c = 0x55;
    return a + get(&b);
}
