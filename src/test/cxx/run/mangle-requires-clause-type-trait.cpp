/* [abi:expressions] a type trait in a requires-clause of a member of a
   class template. */
struct Base {};
struct Derived : Base {};
template <typename T> struct S {
    int v;
    template <typename U> S(U) requires(__is_base_of(T, U)) : v(3) {}
    template <typename U> int f(U) requires(__is_base_of(T, U)) { return 4; }
};
int main()
{
    Derived d;
    S<Base> s(d);
    return !(s.v + s.f(d) == 7);
}
