/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* sema2: [dcl.attr] attributes that change nothing generated, in each
   place the grammar has one: a declaration's, after a declarator-id, a
   decl-specifier's (GNU's), a class-head's, an enum-head's, an
   enumerator's, a namespace's, a parameter's, a function definition's,
   a member's, a pointer's (GNU's), a statement's and an
   attribute-declaration; [[using NS: ...]] and the reserved __name__
   spellings; the program is the same as without them */
namespace [[deprecated]] __attribute__((visibility("default"))) old {
inline namespace __attribute__((abi_tag("v1"))) v1 {
int value = 3;
}
} // namespace old
struct [[nodiscard]] Pair {
    [[maybe_unused]] int first;
    int second [[maybe_unused]];
    int bits [[maybe_unused]] : 4;
    [[nodiscard]] int sum() const { return first + second; }
    __attribute__((always_inline)) int twice() const;
};
int Pair::twice() const { return sum() * 2; }
enum class [[nodiscard]] Colour { red [[deprecated]], green, blue __attribute__((deprecated)) };
[[nodiscard, gnu::hot]] inline int add(int a, [[maybe_unused]] int b)
{
    return a + b;
}
[[using gnu: noinline, cold]] int slow(int x) { return x - 1; }
__attribute__((__pure__, __nonnull__)) int first_of(const int *[[gnu::unused]] p);
int first_of(const int *p) { return *p; }
static int *__attribute__((unused)) unused_pointer;
[[__gnu__::__const__]] int square(int x) { return x * x; }
[[noreturn]] void never();
[[maybe_unused]] static int counter [[maybe_unused]] = 1;
[[gnu::unused]];
int main()
{
    Pair p;
    p.first = 1;
    p.second = 2;
    int x = 0;
    switch (p.sum()) {
    case 3:
        x = 1;
        [[fallthrough]];
    case 4:
        [[likely]] x = x + add(p.twice(), slow(1));
        break;
    default:
        break;
    }
    int one = 1;
    return (x - 7) + (square(3) - 9) * 2 + (first_of(&one) - 1) * 4 +
           (old::value - 3) * 8 + (counter - 1) * 16;
}
