/* cxx-run-flags: -std=c++17 */
/* [class.mem]/6: a member's noexcept-specifier is a complete-class context
   also when it only names a parameter of the class's own type
   (libstdc++'s match_results(match_results&&, const _Alloc&)
   noexcept(noexcept(_Base_type(std::move(__m), __a)))): converting that
   parameter to the base needs the class's bases, which a class
   instantiation has not set up while its member declarations are read. */
template <class T> T &&mv(T &t) noexcept
{
    return static_cast<T &&>(t);
}
struct VB {
    VB() {}
    VB(VB &&, int) noexcept {}
};
template <class A> struct MR : public VB {
    MR(MR &&m, int a) noexcept(noexcept(VB(mv(m), a))) {}
    MR() {}
};
int main()
{
    MR<int> m;
    static_assert(noexcept(MR<int>(static_cast<MR<int> &&>(m), 1)));
    MR<int> k(static_cast<MR<int> &&>(m), 1);
    return 0;
}
