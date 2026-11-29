// Two function lvalues that differ only in noexcept make an lvalue of the
// type without it, which a function reference binds ([impl.clang]; clang's
// CXX/dcl.decl/dcl.init/dcl.init.ref/p4.cpp).
extern "C" int printf(const char *, ...);

int one() { return 1; }
int two() noexcept { return 2; }

int main()
{
    int (&r)() = one;
    volatile bool b = true;
    int (&first)() = b ? r : two;
    int (&second)() = b ? two : r;
    b = false;
    int (&third)() = b ? r : two;
    static_assert(__is_same(decltype(true ? r : two), int (&)()));
    printf("%d %d %d\n", first(), second(), third());
}
