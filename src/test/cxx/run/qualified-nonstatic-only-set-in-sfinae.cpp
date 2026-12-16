template <class T, class... Ts> struct IsVoid { using type = void; };
template <class T> T &&declval() noexcept;
template <int I, class T> struct IC { static constexpr int value = I; };
template <class T, int N> struct Arr { T x[N]; };
template <int Ind, class Tp, class Ti, class = void> struct BuildFUN {
    void S_fun() = delete;
};
template <int Ind, class Tp, class Ti>
struct BuildFUN<Ind, Tp, Ti, typename IsVoid<decltype(Arr<Ti, 1>{{declval<Tp>()}})>::type> {
    static IC<Ind, Ti> S_fun(Ti);
};
template <class... Ts> struct List {};
template <int... Is> struct Seq {};
template <class Tp, class V, class S> struct BuildFUNs;
template <class Tp, class... Ti, int... Ind>
struct BuildFUNs<Tp, List<Ti...>, Seq<Ind...>> : BuildFUN<Ind, Tp, Ti>... {
    using BuildFUN<Ind, Tp, Ti>::S_fun...;
};
struct Mono {};
template <class Tp> using FunType = decltype(BuildFUNs<Tp, List<Mono, unsigned long, char>, Seq<0, 1, 2>>::S_fun(declval<Tp>()));
template <class Tp, class V, class = void> constexpr int accepted = -1;
template <class Tp, class V> constexpr int accepted<Tp, V, typename IsVoid<FunType<Tp>>::type> = FunType<Tp>::value;
struct Other {};
int main()
{
    if (accepted<unsigned long, int> != 1)
        return 1;
    if (accepted<Other, int> != -1)
        return 2;
    return 0;
}
