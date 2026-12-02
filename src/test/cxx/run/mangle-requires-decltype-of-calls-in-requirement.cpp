/* cxx-run-flags: -std=c++20 */
/* [abi:mangle.decltype]: a requirement of a requires-expression in a member
   template's constraint naming std::is_same_v<decltype(std::begin(v)),
   decltype(std::end(v))> with v its parameter: Xsr3stdE9is_same_vIDTcl...E
   (V8's base::SmallVector::insert). */
namespace std {
template <class A, class B> inline constexpr bool is_same_v = false;
template <class A> inline constexpr bool is_same_v<A, A> = true;
template <class C> constexpr auto begin(const C &c) -> decltype(c.begin()) { return c.begin(); }
template <class C> constexpr auto end(const C &c) -> decltype(c.end()) { return c.end(); }
} // namespace std

template <typename T> struct SV {
    template <typename It> T *insert(T *pos, It, It) { return pos; }
    template <typename Container>
        requires requires(const Container &v) {
            std::is_same_v<decltype(std::begin(v)), decltype(std::end(v))>;
        }
    T *insert(T *pos, const Container &values)
    {
        return insert(pos, std::begin(values), std::end(values));
    }
};
struct A {
    int v[2];
    const int *begin() const { return v; }
    const int *end() const { return v + 2; }
};
int main()
{
    SV<int> s;
    A a{{1, 2}};
    int x = 0;
    return s.insert(&x, a) == &x ? 0 : 1;
}
