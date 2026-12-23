/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [over.literal], [lex.ext]: literal operators and the calls
   user-defined literals are: cooked integer, floating, character and string
   operators, a numeric literal operator template, and a namespace's
   through a using-directive */
typedef decltype(sizeof 0) size_t;
namespace units {
inline namespace literals {
constexpr unsigned long long operator""_km(unsigned long long v)
{
    return v * 1000;
}
constexpr long double operator""_km(long double v) { return v * 1000; }
template <char... C> constexpr int operator""_count()
{
    return sizeof...(C);
}
template <char... C> constexpr int operator""_first()
{
    constexpr char all[] = {C...};
    return all[0];
}
}
}
constexpr int operator""_code(char c) { return c; }
constexpr size_t operator""_length(const char *, size_t n) { return n; }
int operator""_second(const char *s, size_t) { return s[1]; }

using namespace units;
static_assert(12_km == 12000 && 0x10_km == 16000 && 1'0_km == 10000);
static_assert(123_count == 3 && 0x1F_count == 4 && 7_first == '7');
static_assert('a'_code == 97 && "hello"_length == 5);

int main()
{
    long double far = 2.5_km;
    return !(far == 2500 && 3_km == 3000 && "xy"_second == 'y' &&
             42_count == 2);
}
