// -fvisibility-inlines-hidden and -fvisibility= in C++: inline functions (in-class definitions,
// inline at namespace scope, specializations of inline templates) are hidden; a class template's
// member defined outside the class without inline is not inline (as clang).  bench/vcc-pic.py.
struct A {
    void in_class() {}
    inline void declared_inline();
    void out_of_line();
    static int counter();
    virtual void v() {}
};
void A::declared_inline() {}
void A::out_of_line() {}
inline int A::counter()
{
    static int k;
    return ++k;
}
inline void free_inline() {}
template <class T> struct B {
    void m() {}
    void n();
};
template <class T> void B<T>::n() {}
template <class T> inline void free_template() {}
inline int inline_variable = 3;
int use()
{
    A a;
    a.in_class();
    a.declared_inline();
    A::counter();
    free_inline();
    B<int> b;
    b.m();
    b.n();
    free_template<int>();
    return inline_variable;
}
