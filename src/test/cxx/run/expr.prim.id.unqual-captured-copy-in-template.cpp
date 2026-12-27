/* cxx-run-flags: -std=c++20 */
/* [expr.prim.id.unqual]/2: a variable that a lambda captures by copy is const in
   it, unless the lambda is mutable, in a template's instantiations too */
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;

template <class T> int wrong(T y)
{
    int result = 0;
    if (!noexcept([=] noexcept(same<const T &, decltype((y))>) {}()))
        result |= 1;
    if (!noexcept([&] noexcept(same<T &, decltype((y))>) {}()))
        result |= 2;
    if (![=] { return same<const T &, decltype((y))>; }())
        result |= 4;
    if (![&] { return same<T &, decltype((y))>; }())
        result |= 8;
    if (![=]() mutable { return same<T &, decltype((y))>; }())
        result |= 16;
    return result;
}
int main()
{
    return wrong(2);
}
