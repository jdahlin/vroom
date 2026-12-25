/* cxx-run-flags: -std=c++20 -fsema2 */
// [enum.udecl]/1: a using-enum-declaration's enumerators hide the classes of the
// same names around, in a generic lambda's template arguments too
extern "C" int printf(const char *, ...);
struct Flex { int i; };
struct Grid {};
namespace N { enum class In { Flow, Flex, Grid }; enum class Out { Block, Inline }; }
template <N::Out o, N::In i> constexpr int map() { return static_cast<int>(o) * 10 + static_cast<int>(i); }
int conv(int k)
{
    using enum N::Out;
    using enum N::In;
    auto h = []<N::Out o>(int j) { if (j) return map<o, Flex>(); return map<o, Grid>(); };
    return h.operator()<Inline>(k) * 100 + map<Block, Flex>();
}
int main() { printf("%d %d\n", conv(1), conv(0)); }
