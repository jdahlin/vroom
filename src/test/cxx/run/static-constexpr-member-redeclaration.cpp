/* [depr.static.constexpr]: a static data member declared constexpr is
   implicitly inline ([dcl.constexpr]/1), so a namespace-scope declaration
   without an initializer redeclares it and is not a second definition */
struct clock_a {
    static constexpr bool is_steady = false;
    static constexpr int count = 3;
};
struct clock_b {
    static constexpr bool is_steady = true;
};
const bool clock_a::is_steady;
const int clock_a::count;
constexpr bool clock_b::is_steady;
namespace {
struct hidden {
    static constexpr int n = 0;
    static constexpr int m = 0;
};
constexpr int hidden::n;
const int hidden::m;
} // namespace
int main() {
    if (hidden::n != hidden::m)
        return 4;
    if (clock_a::is_steady)
        return 1;
    if (clock_a::count != 3)
        return 2;
    if (!clock_b::is_steady)
        return 3;
    return 0;
}
