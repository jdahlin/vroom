/* cxx-run-flags: -std=c++20 */
/* [expr.prim.id.unqual]/3: a captured name in a lambda's noexcept-specifier has
   the type of the closure's member, const unless the lambda is mutable;
   [impl.clang] in decltype((x)) alone, any other operand names the variable
   outside, and not after the parentheses of its parameters */
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;

void overloaded(int &) noexcept;
void overloaded(const int &);

template <class T> bool specialized(T y)
{
    return noexcept([=] noexcept(same<const T &, decltype((y))>) {}()) &&
           noexcept([&] noexcept(same<T &, decltype((y))>) {}());
}
int main()
{
    int y = 0;
    static_assert(noexcept([y] noexcept(same<const int &, decltype((y))>) {}()));
    static_assert(
        noexcept([y] mutable noexcept(same<int &, decltype((y))>) {}()));
    static_assert(noexcept([=] noexcept(same<const int &, decltype((y))>) {}()));
    static_assert(noexcept([&] noexcept(same<int &, decltype((y))>) {}()));
    static_assert(noexcept([y]() noexcept(same<int &, decltype((y))>) {}()));
    static_assert(noexcept([y] noexcept(noexcept(overloaded(y))) {}()));
    static_assert(noexcept([y] noexcept(noexcept(overloaded((y)))) {}()));
    static_assert(noexcept([y]() noexcept(noexcept(overloaded(y))) {}()));
    return !specialized(2);
}
