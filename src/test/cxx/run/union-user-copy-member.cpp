/* A union that declares its own copy and move constructors, as a member of
   a class whose copy is defaulted (LLVM's APFloat::Storage): the union's
   variant member with a non-trivial copy does not delete the union's
   written copy constructor, nor the owner's. */
#include <stdio.h>
inline void *operator new(__SIZE_TYPE__, void *p) noexcept { return p; }

struct X {
    int v;
    X(int x) : v(x) {}
    X(const X &o) : v(o.v + 1) {}
};

union U {
    int tag;
    X x;
    U(int v) : x(v) {}
    U(const U &o) { new (&x) X(o.x); }
    U(U &&o) { new (&x) X(o.x.v + 10); }
    ~U() {}
};

struct C {
    U u;
    C(int v) : u(v) {}
    C(const C &) = default;
    C(C &&) = default;
};

int main()
{
    C a(1);
    C b(a);
    C c(static_cast<C &&>(b));
    printf("%d %d %d\n", a.u.x.v, b.u.x.v, c.u.x.v);
    return 0;
}
