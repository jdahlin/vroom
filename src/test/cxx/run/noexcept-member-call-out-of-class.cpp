/* cxx-run-flags: -std=c++11 */
/* [except.spec]/2: before C++17 the specification is no part of the type: an out-of-class constructor definition
   matches its declaration whose noexcept calls a member function (libstdc++'s _Hashtable) */
struct yes {};
template <class H> struct HT {
    static constexpr bool nm() { return true; }
    HT() : v(0) {}
    HT(HT &&, int, yes) noexcept(nm());
    int v;
};
template <class H> HT<H>::HT(HT &&o, int, yes) noexcept(nm()) : v(o.v) {}
int main()
{
    HT<int> a;
    a.v = 3;
    HT<int> b(static_cast<HT<int> &&>(a), 1, yes());
    return b.v == 3 ? 0 : 1;
}
