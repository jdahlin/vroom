/* [expr.sizeof]/5: sizeof... of an alias template's pack, named with the
   packs of another template beside other arguments */
template <class... T> struct L {}; template <class... T> using LL = L<T..., T...>;
template <unsigned long N> struct Z { static constexpr int n = N; };
template <class... T> using Size = Z<sizeof...(T)>;
template <class... T> using Twice = Size<T..., int, T...>;
template <class... T> struct O { template <class... U> static Twice<T..., U...> m(U...); };
static_assert(decltype(O<int, char>::m(1, 2, 3))::n == 11);
template <int... I> using VSize = Z<sizeof...(I)>;
template <int... I> struct V { using type = VSize<I..., 7, I...>; };
static_assert(V<1, 2>::type::n == 5 && V<>::type::n == 1);
template <class T> struct first; template <class... T> struct first<L<T...>> { using s = Size<void, T...>; };
static_assert(first<L<int, int>>::s::n == 3);
template <int... T> constexpr int count = sizeof...(T);
template <int... A> constexpr int around() { return count<0, A..., 1>; }
int main() { return around<1, 2, 3>() + around<>() - 7; }
