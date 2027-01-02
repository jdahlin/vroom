// C++20's <format>
// since 20
#include <assert.h>
#include <format>
#include <iterator>
#include <limits>
#include <list>
#include <locale>
#include <string>
#include <string_view>

struct Point {
    int x, y;
};
// its own specifier, and a width that is an argument
template <> struct std::formatter<Point> {
    bool swapped = false;
    constexpr auto parse(std::format_parse_context &c)
    {
        auto i = c.begin();
        if (i != c.end() && *i == 's') {
            swapped = true;
            ++i;
        }
        return i;
    }
    auto format(const Point &p, std::format_context &c) const
    {
        return std::format_to(c.out(), "({}, {})", swapped ? p.y : p.x,
                              swapped ? p.x : p.y);
    }
};
enum class Color { red, green };
template <class Ch>
struct std::formatter<Color, Ch> : std::formatter<std::string_view, Ch> {
    auto format(Color c, auto &context) const
    {
        return std::formatter<std::string_view, Ch>::format(
            c == Color::red ? "red" : "green", context);
    }
};
struct Plain {};
static_assert(!std::is_default_constructible_v<std::formatter<Plain>> &&
              !std::is_copy_assignable_v<std::formatter<const int>> &&
              std::is_default_constructible_v<std::formatter<char[4]>> &&
              !std::is_default_constructible_v<std::formatter<wchar_t>>);

struct Groups : std::numpunct<char> {
    char do_thousands_sep() const override
    {
        return '\'';
    }
    char do_decimal_point() const override
    {
        return ',';
    }
    std::string do_grouping() const override
    {
        return "\3\2";
    }
    std::string do_truename() const override
    {
        return "ja";
    }
};
template <class... Args>
static bool fails(std::string_view format, Args... args)
{
    try {
        (void)std::vformat(format, std::make_format_args(args...));
    } catch (const std::format_error &) {
        return true;
    }
    return false;
}

int main()
{
    assert(std::format("{} {:>4}|{:<4}|{:^5}|", 1, 2, 3, 4) ==
           "1    2|3   |  4  |");
    assert(std::format("{1}{0}{{}}", 'a', "b") == "ba{}");
    assert(std::format("{:#x} {:#010b} {:+} {: } {:X}", 255, 5, 7, 8, -171u) ==
           "0xff 0b00000101 +7  8 FFFFFF55");
    assert(std::format("{:.3f} {:e} {:g} {} {}", 3.14159, 12345.678, 1e10, 0.1,
                       1e100) == "3.142 1.234568e+04 1e+10 0.1 1e+100");
    assert(std::format("{:06} {:#.0f} {:#g} {:A}", -1.5, 2.0, 1.5, 0.75) ==
           "-001.5 2. 1.50000 1.8P-1");
    assert(std::format("{:06} {:+F}", std::numeric_limits<double>::infinity(),
                       -std::numeric_limits<float>::infinity()) ==
           "   inf -INF");
    // (as precise as its type: libstdc++ gives the same)
    assert(std::format("{}", 0.1L) == "0.1" &&
           std::format("{}", static_cast<long double>(0.1)) != "0.1");
    assert(std::format("{} {:a}", 1e4000L, 3.0L) == "1e+4000 1.8p+1");
    assert(std::format("{:.5000f}", 1.0).size() == 5002);
    assert(std::format("{} {:s} {:d}", true, false, true) == "true false 1");
    assert(std::format("{:{}.{}}|", "abcdef", 5, 3) == "abc  |");
    // columns: a wide character, and a cluster of two
    assert(std::format("{:*^6}", "\u6f22") == "**\u6f22**");
    assert(std::format("{:.1}", "e\u0301x") == "e\u0301");
    assert(std::format("{:\u00e9>3}", 1) == "\u00e9\u00e91");
    assert(std::format("{} {:s}", Point{1, 2}, Point{1, 2}) ==
           "(1, 2) (2, 1)");
    assert(std::format("{:>6}", Color::green) == " green");
    assert(std::format(L"{} {:>3}", L"wide", 'c') == L"wide   c");
    assert(std::format("{}", static_cast<void *>(nullptr)) == "0x0");
    assert(std::format("{}", static_cast<__int128>(-1) << 100) ==
           "-1267650600228229401496703205376");

    char buffer[32];
    *std::format_to(buffer, "{}-{}", 1, "x") = 0;
    assert(std::string_view(buffer) == "1-x");
    const auto r = std::format_to_n(buffer, 3, "{}", 123456);
    assert(r.out == buffer + 3 && r.size == 6);
    std::list<char> list;
    std::format_to(std::back_inserter(list), "{:>300}", 1);
    assert(list.size() == 300 && list.back() == '1');
    assert(std::formatted_size("{:>1000}{}", 1, 23) == 1002);

    const std::locale groups(std::locale(), new Groups);
    assert(std::format(groups, "{:L} {:.2Lf} {:L}", 1234567, 12345.678, true) ==
           "12'34'567 12'345,68 ja");

    assert(fails("{") && fails("}") && fails("{} {}", 1) &&
           fails("{0} {}", 1, 2) && fails("{:d}", "x") && fails("{:.2}", 1) &&
           fails("{:+}", "x") && fails("{:{}}", 1, -1) && fails("{:c}", 300) &&
           fails("{:99999999999}", 1) && fails("{:{}}", 1, "x"));
    return 0;
}
