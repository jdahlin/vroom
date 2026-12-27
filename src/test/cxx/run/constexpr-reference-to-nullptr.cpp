/* cxx-run-flags: -std=c++17 */
/* [expr.const]/5: a reference bound to a std::nullptr_t prvalue in a constant
   expression (std::pair<J *, int>{nullptr, -1}) */
template <class A, class B> struct Pair {
    A first;
    B second;
    template <class U, class V>
    constexpr Pair(U &&u, V &&v)
        : first(static_cast<U &&>(u)), second(static_cast<V &&>(v))
    {
    }
};
struct Incomplete;
constexpr bool null(const decltype(nullptr) &p) { return p == nullptr; }
int main()
{
    constexpr Pair<Incomplete *, int> done{nullptr, -1};
    static_assert(!done.first && done.second == -1);
    static_assert(null(nullptr));
    Pair<Incomplete *, int> copy = done;
    return copy.first != nullptr || copy.second != -1;
}
