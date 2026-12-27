/* cxx-run-flags: -std=c++20 */
// [cpp.concat]/3, [lex.ext]: ## appends to the ud-suffix a literal ends in:
// ""_length_ ## unit is one user-defined-string-literal, whose name is declared
// by the operator and used by the literals (WebKit's CSS units)
using Size = decltype(sizeof 0);
#define DEFINE_UNIT(name, factor)                                              \
    constexpr int operator""_length_##name(unsigned long long value)           \
    {                                                                          \
        return int(value) * factor;                                            \
    }                                                                          \
    constexpr int operator"" _length_##name(const char *, Size size)           \
    {                                                                          \
        return int(size) * factor;                                             \
    }                                                                          \
    constexpr int operator""_##name(char value)                                \
    {                                                                          \
        return value - '0' + factor;                                           \
    }
#define OF_NUMBER(value, name) value##_length_##name
#define OF_STRING(name) "four"_length_##name
#define OF_CHARACTER(name) '7'_##name
#define STRING(x) #x
#define TEXT(x) STRING(x)

DEFINE_UNIT(px, 1)
DEFINE_UNIT(em, 16)

static_assert(3_length_px == 3 && 3_length_em == 48);
static_assert(OF_NUMBER(2, em) == 32);
static_assert(OF_STRING(px) == 4 && OF_STRING(em) == 64);
static_assert(OF_CHARACTER(em) == 23);

int main()
{
    const char text[] = TEXT(OF_STRING(em));
    return sizeof text != sizeof "\"four\"_length_em" || text[14] != 'e';
}
