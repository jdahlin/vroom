/* cxx-run-flags: -fsema2 */
/* [expr.prim.id.unqual]/2: decltype((n)) in a lambda that would copy n is
   const; [temp.deduct.type]/9: a trailing pack expansion ignored where partial
   specializations are ordered */
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;
int f()
{
    int n = 3;
    auto a = [=] { static_assert(same<decltype((n)), const int &>); static_assert(same<decltype(n), int>); return n; };
    auto b = [&] { static_assert(same<decltype((n)), int &>); return n; };
    auto c = [=]() mutable { static_assert(same<decltype((n)), int &>); return ++n; };
    auto d = [=] { return [=] { static_assert(same<decltype((n)), const int &>); return n; }(); };
    auto e = [n] { static_assert(same<decltype((n)), const int &>); return n; };
    return a() + b() + c() + d() + e();
}
template <class T, class... U> struct A;
template <class T, class U, class... V> struct A<T, U *, V...> { static constexpr int value = 1; };
template <class T, class U> struct A<T, U> { static constexpr int value = 2; };
template <class... U> struct B;
template <class T, class... U> struct B<T, U...> { static constexpr int value = 1; };
template <class T> struct B<T> { static constexpr int value = 2; };
static_assert(A<int, int *>::value == 1 && A<int, int>::value == 2 && A<int, int *, char>::value == 1 && B<int>::value == 2 && B<int, int>::value == 1);
int main() { return f() != 16; }
