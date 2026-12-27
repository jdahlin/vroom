/* [over.literal]/5, [lex.ext]/5: a string literal operator template (C++20) */
extern "C" int printf(const char *, ...);
template <unsigned long N> struct Str { char c[N]; constexpr Str(const char (&s)[N]) : c{} { for (unsigned long i = 0; i < N; i++) c[i] = s[i]; } };
template <Str S> constexpr int operator""_n() { return sizeof S.c * 100 + S.c[0]; }
struct P { char c; constexpr P(const char *s) : c(s[0]) {} }; template <P S> auto operator""_p() { return S; }
namespace A { struct T {}; int operator""_t(unsigned long long); int operator""_t(unsigned long long v) { return v; } }
int main() { using namespace A; printf("%d %d %c %c %d\n", "abc"_n, operator""_n<"xy">(), "qq"_p.c, operator""_p<"z">().c, operator""_t(4ull) + 5_t); }
