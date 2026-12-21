/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.type.decltype]: decltype of a literal alone; a string literal is an
   lvalue. */
static_assert(__is_same(decltype(0), int));
static_assert(__is_same(decltype(0u), unsigned));
static_assert(__is_same(decltype(0l), long));
static_assert(__is_same(decltype(0ull), unsigned long long));
static_assert(__is_same(decltype(1.0), double));
static_assert(__is_same(decltype(1.0f), float));
static_assert(__is_same(decltype(1.0L), long double));
static_assert(sizeof(1.0L) == sizeof(long double));
static_assert(__is_same(decltype('a'), char));
static_assert(__is_same(decltype(L'a'), wchar_t));
static_assert(__is_same(decltype(u8'a'), char8_t));
static_assert(__is_same(decltype(u'a'), char16_t));
static_assert(__is_same(decltype(U'a'), char32_t));
static_assert(__is_same(decltype('ab'), int));
static_assert(__is_same(decltype(true), bool));
static_assert(__is_same(decltype(false), bool));
static_assert(__is_same(decltype(nullptr), decltype(nullptr)));
static_assert(__is_same(decltype("ab"), const char (&)[3]));
static_assert(__is_same(decltype(L"ab"), const wchar_t (&)[3]));
static_assert(__is_same(decltype(u8"ab"), const char8_t (&)[3]));
static_assert(__is_same(decltype("a" "b"), const char (&)[3]));
static_assert(__is_same(decltype((0)), int));
static_assert(__is_same(decltype(("ab")), const char (&)[3]));
int main()
{
    return 0;
}
