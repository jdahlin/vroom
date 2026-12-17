/* cxx-run-flags: -std=c++17 */
/* [temp.over.link]/6, [except.spec]: noexcept(B) is part of a function
   template's type, and each declaration names its own parameter.  A
   redeclaration and a definition with another parameter name are the same
   template: r<true> names one function, not two */
template <bool B> int r(int) noexcept(B);
template <bool B> int r(int) noexcept(B);
template <bool C> int r(int value) noexcept(C) { return value + C; }

/* the same with nothing else of the type dependent in a class */
struct Holder {
    template <bool B> int get() noexcept(B);
    int value;
};
template <bool Other> int Holder::get() noexcept(Other)
{
    return value + Other;
}

template <class T> constexpr bool non_throwing = false;
template <> constexpr bool non_throwing<int (*)(int) noexcept> = true;

auto throwing = r<false>;
auto quiet = r<true>;
static_assert(!non_throwing<decltype(throwing)>);
static_assert(non_throwing<decltype(quiet)>);

int main()
{
    Holder h{4};
    if (r<true>(1) != 2 || r<false>(1) != 1)
        return 1;
    if (quiet(5) != 6 || throwing(5) != 5)
        return 2;
    if (h.get<true>() != 5 || h.get<false>() != 4)
        return 3;
    return 0;
}
