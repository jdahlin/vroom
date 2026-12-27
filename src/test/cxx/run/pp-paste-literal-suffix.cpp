/* cxx-run-flags: -std=c++20 */
/* [cpp.concat]/3, [lex.ext]: ## of a literal and an identifier is one
   user-defined literal */
#include <stddef.h>

constexpr size_t operator""_sr(const char *s, size_t n)
{
    return n + s[0];
}
constexpr size_t operator""_sr(const wchar_t *, size_t n) { return n * 10; }
constexpr size_t operator""_sr(const char8_t *, size_t n) { return n * 100; }
constexpr int operator""_c(char c) { return c + 1; }
constexpr int operator""_cw(char16_t c) { return c + 2; }
constexpr int operator""_n(unsigned long long n) { return int(n) * 3; }
constexpr size_t operator""_srx(const char *, size_t n) { return n + 500; }

#define SR(x) x##_sr
#define C(x) x##_c
#define CW(x) x##_cw
#define N(x) x##_n
#define PASTE(a, b) a##b
#define TWICE(x) SR(x)
#define PASTE2(a, b) PASTE(a, b)
#define NAME "CHECK"

static_assert(SR("abc") == 3 + 'a');
static_assert(SR("a\"b") == 3 + 'a');
static_assert(SR(L"wxy") == 30);
static_assert(SR(u8"wx") == 200);
static_assert(SR(R"(r"w)") == 3 + 'r');
static_assert(C('a') == 'a' + 1);
static_assert(CW(u'a') == 'a' + 2);
static_assert(N(14) == 42);
static_assert(TWICE(NAME) == 5 + 'C');
/* the suffix grows */
static_assert(PASTE2(SR("ab"), x) == 502);

int main()
{
    return SR("CHECK") == 5 + 'C' && C('b') == 'c' ? 0 : 1;
}
