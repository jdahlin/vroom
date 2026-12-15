/* cxx-run-flags: -std=c++20 */
/* [temp.constr.decl]/3, [temp.inst]/15: the trailing requires-clause of a
   member of a class template specialization named as a base is checked where
   the member is used, and its exception specification is instantiated then:
   the derived class is complete by that time (libstdc++'s
   std::ranges::view_interface). */
template <class D>
struct Interface {
    D &derived() { return *static_cast<D *>(this); }
    template <class T>
    static constexpr auto distance(T &t) noexcept(noexcept(t.end() - t.begin()))
    {
        return t.end() - t.begin();
    }
    constexpr auto size() noexcept(noexcept(distance(derived())))
        requires requires { derived().end() - derived().begin(); }
    {
        return distance(derived());
    }
};
struct Range : Interface<Range> {
    int a[3] = {1, 2, 3};
    int *begin() { return a; }
    int *end() { return a + 3; }
};
/* a base argument that is no range: size() is never viable, never needed */
struct NotARange {};
struct Other : Interface<NotARange> {};

int main()
{
    Range r;
    Other o;
    (void)o;
    return r.size() == 3 ? 0 : 1;
}
