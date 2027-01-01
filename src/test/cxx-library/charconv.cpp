// <charconv> [charconv]
#include <assert.h>
#include <charconv>
#include <limits>
#include <string>
#include <string.h>

using std::chars_format;
using std::errc;

template <class... T> static std::string text(T... v)
{
    char b[500];
    const auto r = std::to_chars(b, b + sizeof b, v...);
    assert(r.ec == errc());
    return std::string(b, r.ptr);
}
// what was read: the value, how far, and the error
template <class T, class... F>
static bool reads(const char *s, T value, size_t n, errc e = errc(), F... f)
{
    T v = 42;
    const auto r = std::from_chars(s, s + strlen(s), v, f...);
    return r.ec == e && r.ptr == s + n && v == (e == errc() ? value : T(42));
}

static void integers()
{
    assert(text(0) == "0" && text(-7) == "-7" && text(1234567890123) ==
           "1234567890123");
    assert(text(std::numeric_limits<long long>::min()) ==
           "-9223372036854775808");
    assert(text(255, 16) == "ff" && text(-5, 2) == "-101" &&
           text(35, 36) == "z" && text('A') == "65");
    assert(text(static_cast<__int128>(1) << 100) ==
           "1267650600228229401496703205376");
    char b[2];
    const auto r = std::to_chars(b, b + 2, 123);
    assert(r.ec == errc::value_too_large && r.ptr == b + 2);

    assert(reads("123abc", 123, 3) && reads("-12", -12, 3));
    assert(reads("+1", 0, 0, errc::invalid_argument) &&
           reads(" 1", 0, 0, errc::invalid_argument) &&
           reads("", 0, 0, errc::invalid_argument) &&
           reads("-", 0, 0, errc::invalid_argument));
    assert(reads("-1", 0u, 0, errc::invalid_argument));
    assert(reads<signed char>("-128", -128, 4) &&
           reads<signed char>("128", 0, 3, errc::result_out_of_range) &&
           reads<unsigned char>("255", 255, 3) &&
           reads<unsigned char>("2560x", 0, 4, errc::result_out_of_range));
    assert(reads("18446744073709551615", ~0ull, 20) &&
           reads("18446744073709551616", 0ull, 20, errc::result_out_of_range));
    assert(reads("fFg", 255, 2, errc(), 16) && reads("0x1", 0, 1, errc(), 16));
}

static void floating()
{
    assert(text(0.1) == "0.1" && text(1.0) == "1" && text(-0.0) == "-0");
    assert(text(1e100) == "1e+100" && text(1.5e-7) == "1.5e-07" &&
           text(123456.0) == "123456" && text(0.001) == "0.001");
    assert(text(5e-324) == "5e-324" && text(1.7976931348623157e308) ==
           "1.7976931348623157e+308");
    assert(text(0.1f) == "0.1" && text(16777216.0f) == "16777216" &&
           text(3.4028235e38f) == "3.4028235e+38");
    assert(text(0.1L) == "0.1");
    assert(text(1e23, chars_format::fixed) == "99999999999999991611392");
    assert(text(1.25, chars_format::scientific) == "1.25e+00" &&
           text(1234.5, chars_format::fixed) == "1234.5" &&
           text(1e-9, chars_format::fixed) == "0.000000001");
    assert(text(1e6, chars_format::general) == "1e+06" &&
           text(100000.0, chars_format::general) == "100000");
    assert(text(1.5, chars_format::hex) == "1.8p+0" &&
           text(-1.0, chars_format::hex) == "-1p+0");
    assert(text(3.14159, chars_format::fixed, 2) == "3.14" &&
           text(3.14159, chars_format::scientific, 1) == "3.1e+00" &&
           text(3.14159, chars_format::general, 3) == "3.14");
    assert(text(std::numeric_limits<double>::infinity()) == "inf" &&
           text(-std::numeric_limits<double>::infinity()) == "-inf");
    // each goes back to itself
    double v = 1e-300;
    for (int i = 0; i != 2000; ++i, v *= 2.0197) {
        const std::string s = text(v);
        assert(reads(s.c_str(), v, s.size()));
    }

    assert(reads("1.5e3x", 1500.0, 5) && reads("-.5", -0.5, 3) &&
           reads("2.", 2.0, 2) && reads("1e", 1.0, 1));
    assert(reads("1.5e3", 1.5, 3, errc(), chars_format::fixed) &&
           reads("1.5", 0.0, 0, errc::invalid_argument,
                 chars_format::scientific));
    assert(reads("1.8p1", 3.0, 5, errc(), chars_format::hex) &&
           reads("ff", 255.0, 2, errc(), chars_format::hex));
    assert(reads("1e400", 0.0, 5, errc::result_out_of_range) &&
           reads("1e-400", 0.0, 6, errc::result_out_of_range) &&
           reads("4.9e-324", 4.9e-324, 8));
    assert(reads("-INF", -std::numeric_limits<double>::infinity(), 4) &&
           reads("infinityx", std::numeric_limits<double>::infinity(), 8));
    assert(reads("+1", 0.0, 0, errc::invalid_argument) &&
           reads(".", 0.0, 0, errc::invalid_argument));
    double n = 0;
    const char *const s = "nan(1a)";
    const auto r = std::from_chars(s, s + 7, n);
    assert(r.ptr == s + 7 && n != n);
}

int main()
{
    integers();
    floating();
}
