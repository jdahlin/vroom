/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.conv.fct]/1, [temp.dep.expr]/3: &C::operator T of a dependent type
   T, looked up in the instantiation, in a base class too; [over.over]: a
   conversion function beside a template that converts to its type */
struct A {
    int n;
    operator int() { return n; }
    operator long() { return n + 1; }
    template <class T> operator T *() { static T t = T(n + 2); return &t; }
};
template <class T> struct B : A {
    B(int n) : A{n} {}
    template <class U> static auto address() { return &B::operator U; }
};
template <class U, class C> U call(C &c) { return (c.*(&C::operator U))(); }

struct D {
    operator int() { return 7; }
    template <class T> operator T() { return T(8); }
};

int main()
{
    B<char> b(1);
    if ((b.*b.address<int>())() != 1 || (b.*b.address<long>())() != 2)
        return 1;
    if (call<int>(b) != 1 || call<long>(b) != 2)
        return 2;
    A a{4};
    if (*call<char *>(a) != 6 || *(a.*(&A::operator short *))() != 6)
        return 3;
    D d;
    int (D::*own)() = &D::operator int;
    if ((d.*own)() != 7 || call<char>(d) != 8)
        return 4;
    return 0;
}
