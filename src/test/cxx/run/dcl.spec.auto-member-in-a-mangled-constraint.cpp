/* cxx-run-flags: -std=c++20 -fsema2 */
// [abi:mangling-expression]: a constraint in a symbol names the class template's own variable, whose type is still to
// deduce there (WebKit's Evaluation of LengthPercentage)
extern "C" int printf(const char *, ...);
struct Range { int min, max; };
struct Unit { static constexpr Range range{1, 1}; };
template <class T> struct Value {
    static constexpr auto range = T::range;
    template <class U> int f(U) requires(range.min == range.max) { return 1; }
    int g() requires(range.min == 1) { return 2; }
};
int main() { printf("%d %d\n", Value<Unit>().f(1), Value<Unit>().g()); }
