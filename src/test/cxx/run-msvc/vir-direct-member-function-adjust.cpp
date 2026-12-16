/* cxx-run-vflags: -fvir-cxx=only */
// (MSVC ABI: a pointer to a member of A, single inheritance, is the function alone, so the adjustment is
// dropped and get() reads A: 1, as clang says)
/* [abi:member-function-pointers] a negative `this` adjustment: on AArch64 the
   stored word is twice the adjustment, and halving it keeps the sign. */
extern "C" int printf(const char *, ...);

struct A {
    long a;
};
struct B {
    long b;
    long get() { return b; }
};
struct D : B, A {};

__attribute__((noinline)) long through(A *a, long (A::*f)())
{
    return (a->*f)();
}

int main(int argc, char **)
{
    D d;
    d.a = argc;
    d.b = 2;
    long (D::*f)() = &D::get;
    /* from D's member to A's: A is after B */
    printf("%ld\n", through(&d, static_cast<long (A::*)()>(f)));
}
