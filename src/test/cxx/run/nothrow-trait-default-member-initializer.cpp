/* cxx-run-flags: -std=c++20 */
/* [except.spec]/8, [class.mem]/6: a trait asked from a class's own member function (std::pair's
   noexcept(is_nothrow_default_constructible_v<J>) when a map<string, J> is iterated) knows whether the implicit
   constructor throws although a default member initializer was not analysed yet */
template <class A, class B> struct Pair {
    A first;
    B second;
    constexpr Pair() noexcept(__is_nothrow_constructible(A) && __is_nothrow_constructible(B))
        requires(__is_constructible(A) && __is_constructible(B))
        : first(), second()
    {
    }
};
struct J {
    Pair<int, J> *o = nullptr;
    int n = 3;
    int check() { Pair<int, J> p; return p.second.n == 3 ? 0 : 1; }
};
int main() { J j; return j.check(); }
