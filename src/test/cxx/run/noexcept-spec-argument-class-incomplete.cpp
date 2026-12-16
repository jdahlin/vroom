/* cxx-run-flags: -std=c++17 */
/* [temp.inst]/15, [except.spec]: a container of Pair<int, J> named inside J,
   its member noexcept-specifiers ask whether Pair's traits hold, which needs
   J's size: they wait until J is complete, and Pair keeps its members. */
template <class T> struct Rm { using type = T; };
template <class T> struct Mover {
    T *p = nullptr;
    static constexpr bool nothrow_construct() { return __is_nothrow_constructible(T); }
    static constexpr bool nothrow_assign() { return __is_nothrow_assignable(T &, const T &); }
    void reset() noexcept(nothrow_construct()) { p = nullptr; }
    void copy(const Mover &) noexcept(nothrow_assign()) {}
};
template <class A, class B> struct Pair {
    A first;
    B second;
    Pair() = default;
    Pair(const Pair &) = default;
    Pair &operator=(const Pair &p) noexcept(__is_nothrow_assignable(B &, const B &)) {
        first = p.first;
        second = p.second;
        return *this;
    }
};
struct J {
    Mover<Pair<int, J>> v;
    int n = 7;
    int get() { return v.p->second.n; }
    int size() { return static_cast<int>(sizeof(Pair<int, J>)); }
};
int main()
{
    J j;
    Pair<int, J> p;
    j.v.p = &p;
    if (j.get() != 7)
        return 1;
    if (j.size() < 4)
        return 2;
    return 0;
}
