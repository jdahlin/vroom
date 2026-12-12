/* [temp.arg.nontype]/1, [temp.deduct.type]/13, [temp.class.order]: a
   partial specialization whose non-type parameter's type has a
   placeholder (auto *, auto **, auto (*)(T), auto (*)(T, U)) matches an
   argument whose type has that shape, and deduces U from it; the most
   specialized of those that match is chosen. */
/* cxx-run-flags: -std=c++17 */
template <class T> struct A {
    template <auto X> struct B {
        static int value() { return 0; }
    };
    template <auto *P> struct B<P> {
        static int value() { return 1; }
    };
    template <auto **P> struct B<P> {
        static int value() { return 2; }
    };
    template <auto (*P)(T)> struct B<P> {
        static int value() { return 3; }
    };
    template <class U, auto (*P)(T, U)> struct B<P> {
        static int value() { return static_cast<int>(sizeof(U)); }
    };
};
int n;
int *pn;
void f(int) {}
void g(int, long long) {}
void h(char) {}
int main()
{
    if (A<int>::B<5>::value() != 0 || A<int>::B<&n>::value() != 1)
        return 1;
    if (A<int>::B<&pn>::value() != 2 || A<int>::B<&f>::value() != 3)
        return 2;
    if (A<int>::B<&g>::value() != 8 || A<int>::B<&h>::value() != 1)
        return 3;
    return 0;
}
