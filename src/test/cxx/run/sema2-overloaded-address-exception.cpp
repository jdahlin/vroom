/* cxx-run-flags: -std=c++20 -fsema2 */
/* [except.spec]/13: the exception specification of a specialization is
   found when the function is named, here as the one a template-id or a
   target type chooses of an overload set ([over.over]) */
template <class T> constexpr bool non_throwing = false;
template <> constexpr bool non_throwing<int (*)(int) noexcept> = true;

template <bool B> int r(int value) noexcept(B)
{
    return value + B;
}
template <class T> int wide(T value) noexcept(sizeof(T) > 1)
{
    return static_cast<int>(value) + 10;
}

template <class T> struct A {
    static int s(int value) noexcept(sizeof(T) > 1)
    {
        return value + 1;
    }
    static int s(long) noexcept(sizeof(T) > 1)
    {
        return 0;
    }
    int m(int value) noexcept(sizeof(T) > 1)
    {
        return value + base;
    }
    int m(long)
    {
        return 0;
    }
    template <bool B> int t(int value) noexcept(B)
    {
        return value * base;
    }
    int base;
};

/* no target: the one specialization a template-id names */
auto quiet = r<true>;
auto throwing = &r<false>;
static_assert(non_throwing<decltype(quiet)>);
static_assert(!non_throwing<decltype(throwing)>);
auto member = &A<int>::t<true>;
static_assert(__is_same(decltype(member), int (A<int>::*)(int) noexcept));

/* a target */
int (*deduced)(int) noexcept = wide;
int (*converted)(int) = &r<true>;
int (*of_set)(int) noexcept = A<int>::s;
int (*of_throwing_set)(int) = A<char>::s;
int (A<int>::*member_of_set)(int) noexcept = &A<int>::m;

/* arguments: deduction from the type, and the namespaces associated */
template <class R, class P, bool N> constexpr bool deduces(R (*)(P) noexcept(N))
{
    return N;
}
static_assert(deduces(r<true>) && !deduces(r<false>));
template <class T> int first(T (*f)(int) noexcept, int value)
{
    return f(value);
}
namespace apart
{
struct Key {};
int apply(Key, int (*f)(int), int value)
{
    return f(value);
}
} // namespace apart

template <int (*F)(int) noexcept> int through(int value)
{
    return F(value);
}

int tail(int value)
{
    [[clang::musttail]] return r<true>(value);
}

int main()
{
    if (quiet(1) != 2 || throwing(1) != 1 || deduced(1) != 11 ||
        converted(1) != 2)
        return 1;
    if (of_set(1) != 2 || of_throwing_set(1) != 2)
        return 2;
    A<int> a{4};
    if ((a.*member)(3) != 12 || (a.*member_of_set)(3) != 7)
        return 3;
    if (apart::apply(apart::Key{}, A<int>::s, 5) != 6 ||
        apart::apply(apart::Key{}, r<true>, 5) != 6)
        return 4;
    if (first<int>(A<int>::s, 5) != 6 || through<r<true>>(6) != 7 ||
        tail(7) != 8)
        return 5;
    return 0;
}
