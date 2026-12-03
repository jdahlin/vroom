/* [expr.new]/28: `new A<int>()` selects operator new(size_t, double = 0),
   so the deallocation matched is operator delete(void *, double); the usual
   operator delete, whose body is ill-formed for int, is not instantiated */
#include <stdlib.h>
#include <stddef.h>
static int deleted;
template <class T> struct A {
    int v = 7;
    void *operator new(size_t s, double d = 0) { return malloc(s + (size_t)d); }
    void operator delete(void *p, double) { deleted = 2; free(p); }
    void operator delete(void *p) { T::dealloc(p); }
};
struct D {
    static void dealloc(void *p) { deleted = 1; free(p); }
};
int main()
{
    A<int> *a = new A<int>();
    if (a->v != 7)
        return 1;
    A<D> *b = new A<D>();
    delete b;
    if (deleted != 1)
        return 2;
    return 0;
}
