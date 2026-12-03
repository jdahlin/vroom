// [temp.class.spec]/1, [temp.expl.spec]/1, [dcl.meaning]/1: a partial or
// explicit specialization of a static data member template of a class,
// declared outside it by a qualified template-id (LLVM's Attributor.h:
// AnalysisGetter::HasLegacyWrapper).
template <typename...> using void_t = void;

struct G {
    template <typename A, typename = void> static constexpr bool H = false;
    template <typename A, typename B> static constexpr int V = 0;
};

template <typename A>
constexpr bool G::H<A, void_t<typename A::L>> = true;

template <typename A> constexpr int G::V<A, int> = 1;
template <> constexpr int G::V<int, char> = 2;

struct W {
    using L = int;
};

int main()
{
    if (!G::H<W>)
        return 1;
    if (G::H<int>)
        return 2;
    if (G::V<char, int> != 1)
        return 3;
    if (G::V<char, char> != 0)
        return 4;
    if (G::V<int, char> != 2)
        return 5;
    return 0;
}
