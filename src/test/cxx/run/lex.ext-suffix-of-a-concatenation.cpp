// cxx-run-flags: -std=c++23
// [lex.ext]/8: the ud-suffix of any of the concatenated string-literals is
// applied to the result of the concatenation (LibreOffice's
// u"table "_ustr "\n")
extern "C" int printf(const char *, ...);
struct S { char16_t const *p; decltype(sizeof 0) n; };
constexpr S operator""_u(char16_t const *p, decltype(sizeof 0) n) { return {p, n}; }
constexpr S operator""_c(char const *p, decltype(sizeof 0) n) { return {nullptr, n}; }
template<typename T, int N> struct F { T s[N]; constexpr F(T const (&a)[N]) { for (int i = 0; i < N; i++) s[i] = a[i]; } };
template<F f> constexpr int operator""_t() { return sizeof(f.s); }
static_assert((u"ab"_u "cd").n == 4);
static_assert((u"ab"_u u"cd").n == 4);
static_assert((u"ab" "cd"_u).n == 4);
static_assert((u"ab"_u "cd"_u "e").n == 5);
static_assert(("ab" "c"_c "cd").n == 5);
static_assert((u"ab"_u "cd").p[3] == u'd');
static_assert("ab"_t "c" == 4);
static_assert((u"a'b"_u "c'").n == 5);
static_assert((uR"x(a"_no)x"_u "c").n == 6);
constexpr int operator""_ch(char c) { return c; }
static_assert('"'_ch == '"' && '\''_ch == '\'');
int main()
{
    S s = u"ab"_u "cd"_u "e";
    for (decltype(sizeof 0) i = 0; i <= s.n; i++)
        printf("%d ", s.p[i]);
    printf("%d %d\n", static_cast<int>(s.n), "ab"_t "c");
}
