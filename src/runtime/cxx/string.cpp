// string's members for char and wchar_t, and the conversions of numbers [string.conversions].
#include <__v/stdexcept.h>
#include <__v/string.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

namespace std
{
inline namespace __v1
{

template class basic_string<char>;
template class basic_string<wchar_t>;

// strtol and its like, with their errors thrown.  errno is as it was
template <class Value, class String, class Parse>
static Value parse(const char *name, const String &text, size_t *end_at,
                   Parse read)
{
    const int before = errno;
    errno = 0;
    typename String::value_type *end = nullptr;
    const Value value = read(text.c_str(), &end);
    const int error = errno;
    errno = before;
    if (end == text.c_str())
        __throw_invalid_argument(name);
    if (error == ERANGE)
        __throw_out_of_range(name);
    if (end_at)
        *end_at = static_cast<size_t>(end - text.c_str());
    return value;
}

#define INTEGER(NAME, TYPE, NARROW, WIDE)                                      \
    TYPE NAME(const string &text, size_t *end_at, int base)                    \
    {                                                                          \
        return parse<TYPE>(#NAME, text, end_at, [&](const char *s, char **e) { \
            return NARROW(s, e, base);                                         \
        });                                                                    \
    }                                                                          \
    TYPE NAME(const wstring &text, size_t *end_at, int base)                   \
    {                                                                          \
        return parse<TYPE>(                                                    \
            #NAME, text, end_at,                                               \
            [&](const wchar_t *s, wchar_t **e) { return WIDE(s, e, base); });  \
    }
INTEGER(stol, long, strtol, wcstol)
INTEGER(stoul, unsigned long, strtoul, wcstoul)
INTEGER(stoll, long long, strtoll, wcstoll)
INTEGER(stoull, unsigned long long, strtoull, wcstoull)
#undef INTEGER

template <class String>
static int stoi_of(const String &text, size_t *end_at, int base)
{
    size_t end = 0;
    const long value =
        parse<long>("stoi", text, &end, [&](const auto *s, auto **e) -> long {
            if constexpr (sizeof(*s) == 1)
                return strtol(s, e, base);
            else
                return wcstol(s, e, base);
        });
    if (value < INT_MIN || value > INT_MAX)
        __throw_out_of_range("stoi");
    if (end_at)
        *end_at = end;
    return static_cast<int>(value);
}
int stoi(const string &text, size_t *end_at, int base)
{
    return stoi_of(text, end_at, base);
}
int stoi(const wstring &text, size_t *end_at, int base)
{
    return stoi_of(text, end_at, base);
}

#define FLOATING(NAME, TYPE, NARROW, WIDE)                                     \
    TYPE NAME(const string &text, size_t *end_at)                              \
    {                                                                          \
        return parse<TYPE>(#NAME, text, end_at, [](const char *s, char **e) {  \
            return NARROW(s, e);                                               \
        });                                                                    \
    }                                                                          \
    TYPE NAME(const wstring &text, size_t *end_at)                             \
    {                                                                          \
        return parse<TYPE>(                                                    \
            #NAME, text, end_at,                                               \
            [](const wchar_t *s, wchar_t **e) { return WIDE(s, e); });         \
    }
FLOATING(stof, float, strtof, wcstof)
FLOATING(stod, double, strtod, wcstod)
FLOATING(stold, long double, strtold, wcstold)
#undef FLOATING

template <class String, class Value> static String digits_of(Value value)
{
    const bool negative = value < 0;
    auto left = static_cast<unsigned long long>(value);
    if (negative)
        left = 0 - left;
    typename String::value_type digits[21];
    auto *const end = digits + 21;
    auto *p = end;
    do {
        *--p = static_cast<typename String::value_type>('0' + left % 10);
        left /= 10;
    } while (left);
    if (negative)
        *--p = '-';
    return String(p, static_cast<size_t>(end - p));
}
#define INTEGER(TYPE)                                                          \
    string to_string(TYPE value)                                               \
    {                                                                          \
        return digits_of<string>(value);                                       \
    }                                                                          \
    wstring to_wstring(TYPE value)                                             \
    {                                                                          \
        return digits_of<wstring>(value);                                      \
    }
INTEGER(int)
INTEGER(unsigned)
INTEGER(long)
INTEGER(unsigned long)
INTEGER(long long)
INTEGER(unsigned long long)
#undef INTEGER

string to_string(long double value)
{
    string text;
    const int length = snprintf(nullptr, 0, "%Lf", value);
    text.resize(static_cast<size_t>(length));
    snprintf(text.data(), text.size() + 1, "%Lf", value);
    return text;
}
string to_string(double value)
{
    return to_string(static_cast<long double>(value));
}
string to_string(float value)
{
    return to_string(static_cast<long double>(value));
}
wstring to_wstring(long double value)
{
    const string text = to_string(value);
    return wstring(text.begin(), text.end());
}
wstring to_wstring(double value)
{
    return to_wstring(static_cast<long double>(value));
}
wstring to_wstring(float value)
{
    return to_wstring(static_cast<long double>(value));
}

} // namespace __v1
} // namespace std
