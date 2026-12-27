/* [temp.variadic]/5, [over.match.class.deduct]/1: a class template of a pack deduced from its constructor */
extern "C" int printf(const char*,...);
template <class... S> struct Ref {
    static constexpr int count = sizeof...(S);
    const char *in[count];
    constexpr Ref(const S &...s) noexcept : in{s...} {}
};
template <unsigned... N> constexpr auto f(const char (&...s)[N]) { return Ref(s...); }
int main() {
    Ref q{"abc", "defgh"};
    auto g = f("a", "bc", "d");
    printf("%s %d %d %s\n", __PRETTY_FUNCTION__, q.count, g.count, g.in[1]);
}
