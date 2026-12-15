/* [temp.variadic]/2: two function parameter packs, the class's (Ts) and the
   function template's own (Us), each named in its own sizeof... and
   expansion: libstdc++'s __tuple_concater::_S_do(_Tp&&, _Tpls&&..., _Us&&...)
   with Us empty. */
struct R { int v; };
template <class Ret, class... Tpls> struct Concater;
template <class Ret> struct Concater<Ret> {
    template <class... Us> static constexpr Ret run(Us &&...us) { return Ret{static_cast<int>(sizeof...(us))}; }
};
template <class Ret, class Tp, class... Tpls> struct Concater<Ret, Tp, Tpls...> {
    template <class... Us> static constexpr Ret run(Tp &&tp, Tpls &&...tps, Us &&...us)
    {
        return Concater<Ret, Tpls...>::run(static_cast<Tpls &&>(tps)..., us..., tp);
    }
};
int main()
{
    if (Concater<R, int, char, long>::run(1, 'a', 3L).v != 3)
        return 1;
    return 0;
}
