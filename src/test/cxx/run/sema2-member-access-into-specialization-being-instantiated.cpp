/* cxx-run-flags: -std=c++20 */
/* [expr.ref]/4: "The class type shall be complete unless the class member
   access appears in the definition of that class."  A member function
   template's default template argument names the specialization being
   instantiated, and its return type reaches into it from a member
   declared later (Boost.Beast's is_fields_helper). */
template <class T> T &&dv();
struct Yes {
    static const bool value = true;
};
struct No {
    static const bool value = false;
};

template <class T> struct H : T {
    template <class U = H>
    static auto f1(int) -> decltype(dv<U const &>().get(), Yes());
    static auto f1(...) -> No;
    using t1 = decltype(f1(0));
};

struct A {
    int get() const;
};
struct B {};

int main()
{
    if (!H<A>::t1::value)
        return 1;
    if (H<B>::t1::value)
        return 2;
    return 0;
}
