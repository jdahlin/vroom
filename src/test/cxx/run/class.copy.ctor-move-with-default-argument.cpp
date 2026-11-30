/* [class.copy.ctor]/3: B(B&&, int = 0) is a move constructor (all other
   parameters have default arguments), known as one when the implicit
   special members are declared, before the class's default arguments are
   analysed ([class.mem]/6): B(const B&) = default stays the copy
   constructor, and D's implicit move constructor calls B's with the default
   argument ([except.spec]/12 Example 3).  (C makes the copy constructor
   non-trivial: clang -O0 emits a trivial one nowhere.) */
struct C {
    int c = 5;
    C() {}
    C(const C &o) : c(o.c + 1) {}
};
struct B {
    C member;
    int v;
    int how;
    B() : v(1), how(0) {}
    B(const B &) = default;
    B(B &&o, int k = 40) : v(o.v + k), how(2) {}
};
struct D : B {};
int main()
{
    B b;
    B copy(b);
    if (copy.v != 1 || copy.how != 0 || copy.member.c != 6)
        return 1;
    B moved(static_cast<B &&>(b));
    if (moved.v != 41 || moved.how != 2)
        return 2;
    D d;
    D dc(d);
    if (dc.v != 1 || dc.how != 0)
        return 3;
    D dm(static_cast<D &&>(d));
    if (dm.v != 41 || dm.how != 2)
        return 4;
    return 0;
}
