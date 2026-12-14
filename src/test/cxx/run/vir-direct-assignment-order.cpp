// The direct builder's overloaded assignments written as operators, virtual
// and non-member: the right operand is evaluated first ([over.match.oper]/2).
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

struct Base {
    int v = 0;
    virtual Base &operator=(int x) { v = x; return *this; }
};
struct Derived : Base {
    Base &operator=(int x) override { v = x * 2; return *this; }
};
struct Big { long a, b, c; };
struct S { long v; };
S &operator+=(S &s, Big b) { s.v += b.a + b.c; return s; }
enum class E { A, B };
E &operator|=(E &l, E r) { l = r; return l; }

Derived d;
S s{1};
E e = E::A;

Base &object()
{
    printf("left ");
    return d;
}
int number()
{
    printf("right ");
    return 5;
}
S &sum()
{
    printf("left ");
    return s;
}
Big big()
{
    printf("right ");
    return {2, 3, 4};
}
E &flags()
{
    printf("left ");
    return e;
}
E flag()
{
    printf("right ");
    return E::B;
}

int main()
{
    object() = number();
    printf("%d\n", d.v);
    sum() += big();
    printf("%ld\n", s.v);
    flags() |= flag();
    printf("%d\n", static_cast<int>(e));
}
