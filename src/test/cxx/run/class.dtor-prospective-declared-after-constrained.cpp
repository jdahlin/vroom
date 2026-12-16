/* [class.dtor]/4: the constrained destructor is selected whatever the order, also before one only declared */
/* cxx-run-flags: -std=c++20 */
int n;
template <bool B> struct X {
    ~X() requires B { n = n * 10 + 1; }
    ~X() { n = n * 10 + 2; }
};
template <bool B> struct Y {
    ~Y() { n = n * 10 + 3; }
    ~Y() requires B { n = n * 10 + 4; }
};
template <bool B> struct Z {
    ~Z() requires B { n = n * 10 + 5; }
    ~Z();
};
int main()
{
    { X<true> a; }
    { X<false> a; }
    { Y<true> a; }
    { Y<false> a; }
    { Z<true> a; }
    return n != 12435;
}
