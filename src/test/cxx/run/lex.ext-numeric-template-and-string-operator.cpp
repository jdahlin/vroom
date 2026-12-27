/* cxx-run-flags: -std=c++20 */
/* one suffix with a numeric literal operator template and operators for strings, as "s" is with
   both <string>'s and <chrono>'s literals: a string is never the template's, a number is */
using size = decltype(sizeof 0);

namespace durations {
template <char... digits> constexpr int operator""_s()
{
    int value = 0;
    ((value = value * 10 + (digits - '0')), ...);
    return value;
}
constexpr long double operator""_s(long double seconds) { return seconds; }
}
namespace strings {
constexpr int operator""_s(const char *text, size length) { return text[0] + static_cast<int>(length); }
constexpr int operator""_s(const char8_t *, size length) { return -static_cast<int>(length); }
}

/* a string literal operator template takes the string */
template <size n> struct Text {
    char characters[n];
    constexpr Text(const char (&from)[n])
    {
        for (size i = 0; i < n; i++)
            characters[i] = from[i];
    }
};
template <Text text> constexpr int operator""_t() { return sizeof text.characters; }

using namespace durations;
using namespace strings;

static_assert(12_s == 12);
static_assert(1.5_s == 1.5L);
static_assert("a"_s == 'a' + 1);
static_assert(u8"abc"_s == -3);

int main()
{
    if ("bc"_s != 'b' + 2 || 345_s != 345 || "four"_t != 5)
        return 1;
    return 0;
}
