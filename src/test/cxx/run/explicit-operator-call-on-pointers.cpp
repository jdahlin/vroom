/* cxx-run-flags: -std=c++20 */
/* [over.oper]/6: an operator template of the name has no viable
   specialization for arguments of no class or enumeration type; the
   explicit call operator<(p, q) in a requires-expression is then a
   substitution failure, not a refusal (libstdc++'s std::less<void> on
   pointers); the harness has no C++ library, so only the check is here. */
template <class T>
struct Wrapper {
    T value;
};
template <class T>
bool operator<(const Wrapper<T> &a, const Wrapper<T> &b)
{
    return a.value < b.value;
}
template <class T>
T declared_value();
template <class T, class U>
constexpr bool has_free_less =
    requires { operator<(declared_value<T>(), declared_value<U>()); };

int main()
{
    static_assert(!has_free_less<int *, int *>);
    int a[2];
    Wrapper<int> x{1}, y{2};
    if (a + 1 < a)
        return 1;
    return x < y ? 0 : 1;
}
