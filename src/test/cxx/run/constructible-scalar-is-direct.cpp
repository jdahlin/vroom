/* cxx-run-flags: -std=c++20 */
/* [meta.unary.prop]/8: is_constructible<T, Args...> is T t(declval<Args>()...): direct-initialization, of a scalar too,
   which an ambiguous explicit conversion function refuses */
struct Ambiguous {
    operator int() const &;
    explicit operator const int &() const &;
};
struct Boolean {
    explicit operator bool() const { return true; }
};
struct Refers {
    explicit operator int &() const;
};
enum class Scoped { A };
static_assert(!__is_constructible(int, const Ambiguous &));
static_assert(!__is_constructible(const int, const Ambiguous &));
static_assert(__is_constructible(bool, Boolean) && !__is_convertible(Boolean, bool));
static_assert(__is_constructible(int &, Refers) && !__is_convertible(Refers, int &));
static_assert(__is_constructible(bool, decltype(nullptr)) && !__is_convertible(decltype(nullptr), bool));
static_assert(!__is_constructible(int, Scoped) && !__is_constructible(int *, long));
template <class T> struct Pair {
    T first;
    template <class U>
        requires __is_constructible(T, U)
    Pair(U &&u) : first(static_cast<U &&>(u))
    {
    }
};
int main()
{
    return !Pair<bool>(Boolean()).first;
}
