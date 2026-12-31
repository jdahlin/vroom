/* A value read in a loop, with calls that lie between it and the loop in the order of the blocks but on another way,
 * lives across no call: it stays in a register (a rare call saves the pointers that live across it, 64 bits each).
 *
 * Why: such a value was taken to cross them by the order of the blocks alone; V8's typed arrays' Fill wrote it to the
 * stack in eight places.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: fill: mov[blzs]\S*\t[^\n]*\(%rsp\)
 */
extern "C" void *memset(void *, int, unsigned long); [[noreturn]] void abort_();
long convert(double);
extern "C" int *fill(unsigned char *p, unsigned char *e, double d, double *h, int *slow, int *w)
{
    unsigned char v;
    if (w[0] & 1) { d = *h; if (!(d > 0)) v = 0; else if (d > 255) v = 255; else v = (unsigned char)convert(d); }
    else { int k = w[0] >> 1; if (k < 0) v = 0; else if (k > 255) v = 255; else v = (unsigned char)k; }
    long n = w[9]; if (n > 77) abort_(); long m = w[n]; p += n; e += m;
    if (!(*slow & 8)) { if (v == 0 || v == 255) { memset(p, (signed char)v, (unsigned long)(e - p)); return w; } if (e - p <= 0) return w; memset(p, v, (unsigned long)(e - p)); return w; }
    if (p == e) return w;
    for (volatile unsigned char *q = p; q != e; ++q) *q = v;
    return w;
}
