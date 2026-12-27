/* cxx-run-flags: -std=c++20 */
/* [dcl.init.ref]/5.4.3: only top-level cv-qualifiers are dropped for the converting constructors considered: a B * makes
   a const B * temporary for a T && parameter, not a T one */
template <bool, class T = void> struct EnableIf {
};
template <class T> struct EnableIf<true, T> {
    typedef T type;
};
template <class T> struct Expected {
    T value;
    int how;
    template <class U, class = typename EnableIf<__is_same(__decay(U), T)>::type>
    Expected(const U &u) : value(u), how(1)
    {
    }
    Expected(T &&t) : value(t), how(2) {}
    Expected(Expected &&o) : value(o.value), how(o.how) {}
};
struct Object {
};
static Object object;
struct Unique {
    Object *get() const { return &object; }
};
Expected<const Object *> made(const Unique &u)
{
    return u.get();
}
int main()
{
    Expected<const Object *> e = made(Unique());
    return e.value != &object || e.how != 2;
}
