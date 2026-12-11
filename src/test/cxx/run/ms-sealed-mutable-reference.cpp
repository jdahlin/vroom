/* cxx-run-flags: -fms-extensions -fms-compatibility */
/* [impl.clang] Microsoft's sealed is final's spelling in a virt-specifier
   (the class is dynamic: one pointer), and -fms-compatibility takes a
   mutable reference member (a warning) as an ordinary reference. */
#include <stdio.h>

class SealedDestructor {
    virtual ~SealedDestructor() sealed;
};
struct Sealed {
    virtual void f() sealed;
};
struct S {
    mutable int &a;
    S(int &b) : a(b) {}
};

int main()
{
    int x = 3;
    S s(x);
    s.a = 4;
    printf("%zu %zu %d\n", sizeof(SealedDestructor), sizeof(Sealed), x);
    return 0;
}
