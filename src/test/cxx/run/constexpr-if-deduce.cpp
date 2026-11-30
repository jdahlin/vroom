/* [dcl.type.auto.deduct]/2: a discarded return statement ([stmt.if]/2) does
   not deduce the return type, outside a template too */
template <typename T, typename U> constexpr bool same = false;
template <typename T> constexpr bool same<T, T> = true;

auto a() {
    if constexpr (false)
        return 0;
}
static_assert(same<decltype(a()), void>);

auto b() {
    if constexpr (false)
        return 0;
    else
        return 2.5;
}
static_assert(same<decltype(b()), double>);

auto c() {
    if constexpr (true)
        return 'x';
    else
        return 1L;
}
static_assert(same<decltype(c()), char>);

int main() {
    a();
    if (b() != 2.5 || c() != 'x')
        return 1;
    return 0;
}
