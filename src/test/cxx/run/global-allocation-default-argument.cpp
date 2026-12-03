/* [basic.stc.dynamic.allocation]/1: a global allocation function whose
   later parameter has a default argument (LLVM's operator new(size_t,
   MCContext &, size_t Alignment = 8)), and ::operator new(s) beside it */
#include <stddef.h>
struct Ctx { char buf[64]; size_t used = 0; size_t align = 0; };
inline void *operator new(size_t n, Ctx &c, size_t alignment = 8)
{
    void *p = c.buf + c.used;
    c.used += n;
    c.align = alignment;
    return p;
}
inline void operator delete(void *, Ctx &, size_t) {}
struct CD {
    int v = 4;
    void *operator new(size_t s) { return ::operator new(s); }
    void operator delete(void *p) { ::operator delete(p); }
};
int main()
{
    Ctx c;
    int *a = new (c) int(1);
    int *b = new (c, 16) int(2);
    CD *d = new CD;
    int r = d->v;
    delete d;
    return *a + *b + r == 7 && c.align == 16 && c.used == 2 * sizeof(int) ? 0 : 1;
}
