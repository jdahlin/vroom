// <iostream>, <sstream>, <fstream>, <iomanip>, <locale>, and the iterators of streams.
#include <algorithm>
#include <bitset>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <locale>
#include <memory>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>
static int bad;
#define CHECK(...) ((__VA_ARGS__) ? (void)0 : (void)(bad++, std::printf("line %d: %s\n", __LINE__, #__VA_ARGS__)))
template <class... T> static std::string out(const T &...v)
{
    std::ostringstream o;
    (o << ... << v);
    return o.str();
}
#define IS(text, ...)                                                          \
    do {                                                                       \
        const std::string got = out(__VA_ARGS__);                              \
        if (got != text)                                                       \
            bad++, std::printf("line %d: %s\n", __LINE__, got.c_str());        \
    } while (0)

static void numbers()
{
    IS("1 -2 3 18446744073709551615 -9223372036854775808", 1, ' ', -2L, ' ', short(3), ' ', ~0ull, ' ', std::numeric_limits<long long>::min());
    IS("ff 0xff 0XFF 377 0377 ffffffff 0", std::hex, 255, ' ', std::showbase, 255, ' ', std::uppercase, 255, ' ', std::oct, std::noshowbase, 255, ' ', std::showbase, 255, ' ', std::hex, std::nouppercase, std::noshowbase, -1, ' ', 0);
    IS("ffff", std::hex, short(-1));
    IS("+5 -5 5", std::showpos, 5, ' ', -5, ' ', 5u);
    IS("   42|42   |-   42|0x  2a", std::setw(5), 42, '|', std::setw(5), std::left, 42, '|', std::setw(6), std::internal, -42, '|', std::hex, std::showbase, std::setw(6), 42);
    IS("00042 x  y", std::setfill('0'), std::setw(5), 42, std::setfill(' '), std::setw(2), 'x', std::setw(3), "y");
    IS("3.14159 1e+20 0.0001 1e-05 100000 1e+06 2", 3.14159265, ' ', 1e20, ' ', 0.0001, ' ', 0.00001, ' ', 100000.0, ' ', 1000000.0, ' ', 2.0f);
    IS("3.14 3.1416 3.142e+00 2.000", std::setprecision(3), 3.14159265, ' ', std::fixed, std::setprecision(4), 3.14159265, ' ', std::scientific, std::setprecision(3), 3.14159265, ' ', std::fixed, 2.0);
    IS("0x1.8p+1 3 2.00000 inf -inf", std::hexfloat, 3.0, std::defaultfloat, ' ', 3.0, ' ', std::showpoint, 2.0, ' ', std::numeric_limits<double>::infinity(), ' ', -std::numeric_limits<double>::infinity());
    IS("1.5 0.1000000000000000055511", 1.5L, ' ', std::setprecision(22), 0.1);
    CHECK(out(std::fixed, 1e300).size() == 308);
    IS("1 0 true false", true, ' ', false, ' ', std::boolalpha, true, ' ', false);
    int x;
    CHECK(out(static_cast<void *>(&x)).substr(0, 2) == "0x");
    IS("0 nullptr", static_cast<void *>(nullptr), ' ', nullptr);
    IS("aBc", 'a', static_cast<signed char>('B'), static_cast<unsigned char>('c'));
    IS("text string view 0101", "text ", std::string("string "), std::string_view("view "), std::bitset<4>(5));
    IS("  ab", std::setw(4), std::string("ab"));
    auto p = std::make_shared<int>(1);
    CHECK(out(p) == out(p.get()));
}
static void reading()
{
    std::istringstream i("12 -7 0x1f 077 3.5e2 word 99999999999 1 x");
    int a = 0, b = 0, c = 0, d = 0, e = 0;
    double f = 0;
    std::string w;
    i >> a >> b >> std::hex >> c >> std::oct >> d >> std::dec >> f >> w;
    CHECK(i.good() && a == 12 && b == -7 && c == 31 && d == 63 && f == 350 && w == "word");
    CHECK(!(i >> e) && e == std::numeric_limits<int>::max() && !i.eof());
    i.clear();
    bool t = false;
    CHECK(i >> t && t && !(i >> e) && e == 0);
    i.clear();
    char x = 0;
    CHECK(i >> x && x == 'x' && !(i >> x) && i.eof());
    std::istringstream u("-1 +4 4294967296 .5 -.25 1e400 5.");
    unsigned v = 0;
    CHECK(u >> v && v == 4294967295u && u >> v && v == 4 && !(u >> v) && v == 4294967295u);
    u.clear();
    CHECK(u >> f && f == 0.5 && u >> f && f == -0.25 && !(u >> f) && f == std::numeric_limits<double>::max());
    u.clear();
    CHECK(u >> f && f == 5 && u.eof() && !u.fail());
    std::istringstream l("one\ntwo words\n\nlast");
    std::vector<std::string> lines;
    for (std::string s; std::getline(l, s);)
        lines.push_back(s);
    CHECK(lines.size() == 4 && lines[1] == "two words" && lines[2].empty() && lines[3] == "last" && l.eof() && l.fail());
    std::istringstream h("true false  maybe");
    bool y = false, z = true;
    CHECK(h >> std::boolalpha >> y >> z && y && !z && !(h >> y));
    std::istringstream g("abcdef\nrest of it");
    char buffer[8];
    g.get(buffer, 4);
    CHECK(std::string(buffer) == "abc" && g.gcount() == 3 && g.peek() == 'd' && g.get() == 'd' && g.unget() && g.get() == 'd');
    g.getline(buffer, 8);
    CHECK(std::string(buffer) == "ef" && g.gcount() == 3 && g.tellg() == std::streampos(7));
    g.ignore(100, ' ');
    g.read(buffer, 2);
    CHECK(buffer[0] == 'o' && g.gcount() == 2 && g.seekg(-2, std::ios::end) && g >> w && w == "it");
    std::istringstream n("  7 8 9");
    CHECK(std::vector<int>(std::istream_iterator<int>(n), {}) == std::vector<int>{7, 8, 9});
    std::istringstream all("a b\n");
    CHECK(std::string(std::istreambuf_iterator<char>(all), {}) == "a b\n");
    std::istringstream q("  \"a \\\"b\\\" c\" plain");
    std::string q1, q2;
    CHECK(q >> std::quoted(q1) >> std::quoted(q2) && q1 == "a \"b\" c" && q2 == "plain");
    IS("\"a \\\"b\"", std::quoted("a \"b"));
    std::bitset<4> bits;
    std::istringstream r("1011");
    CHECK(r >> bits && bits == 11);
    std::istringstream sw("abcdef");
    CHECK(sw >> std::setw(3) >> w && w == "abc" && sw.width() == 0);
}
static void strings()
{
    std::stringstream s;
    s << "x=" << 42;
    std::string a;
    s >> a;
    CHECK(a == "x=42" && s.eof());
    s.clear();
    s.str("new");
    CHECK(s.str() == "new" && s >> a && a == "new");
    std::ostringstream o;
    for (int i = 0; i < 10000; i++)
        o << i % 10;
    CHECK(o.str().size() == 10000 && o.str()[9999] == '9' && o.tellp() == std::streampos(10000));
    o.seekp(0);
    o << "AB";
    CHECK(o.str().substr(0, 3) == "AB2" && o.str().size() == 10000);
    std::ostringstream m = std::move(o);
    m << "C";
    CHECK(m.str().substr(0, 4) == "ABC3");
    std::ostringstream at("start ", std::ios::ate);
    at << "end";
    CHECK(at.str() == "start end");
    std::stringstream x("left"), y("right");
    swap(x, y);
    CHECK(x.str() == "right" && y.str() == "left" && x >> a && a == "right");
    CHECK((std::ostringstream() << "r" << 1).str() == "r1");
    std::vector<int> v{1, 2, 3};
    std::ostringstream it;
    std::copy(v.begin(), v.end(), std::ostream_iterator<int>(it, ","));
    CHECK(it.str() == "1,2,3,");
    std::ostringstream c;
    c << std::istringstream("whole buffer").rdbuf();
    CHECK(c.str() == "whole buffer");
#if __cplusplus >= 202002L
    CHECK(it.view() == "1,2,3," && std::ostringstream(std::string("q")).str() == "q");
#endif
}
static void files()
{
    const std::string name = "/tmp/vroom-streams-test." + std::to_string(getpid());
    {
        std::ofstream f(name);
        CHECK(f.is_open() && f << "first line\n" << 12345 << '\n');
        for (int i = 0; i < 20000; i++)
            f << "line " << i << '\n';
        f << std::string(100000, 'z');
    }
    {
        std::ifstream f(name);
        std::string s;
        int n = 0, k = 0;
        CHECK(std::getline(f, s) && s == "first line" && f >> n && n == 12345);
        bool right = true;
        for (int i = 0; i < 20000; i++)
            right &= bool(f >> s >> k) && s == "line" && k == i;
        CHECK(right && f >> s && s.size() == 100000 && f.eof());
        f.clear();
        f.seekg(6);
        CHECK(f >> s && s == "line" && f.tellg() == std::streampos(10) && f.seekg(-3, std::ios::end) && f >> s && s == "zzz");
        f.clear();
        f.seekg(0);
        std::stringstream whole;
        whole << f.rdbuf();
        CHECK(whole.str().size() > 100000 && whole.str().substr(0, 5) == "first");
        std::ifstream g(std::move(f));
        CHECK(g.is_open() && !f.is_open());
    }
    {
        std::fstream f(name, std::ios::in | std::ios::out | std::ios::trunc);
        std::string s;
        f << "hello world";
        f.seekg(6);
        CHECK(f >> s && s == "world");
        f.clear();
        f.seekp(0);
        f << "J";
        f.seekg(0);
        CHECK(f >> s && s == "Jello");
    }
    {
        std::ofstream f(name, std::ios::app);
        f << "!";
    }
    {
        std::ifstream f(name, std::ios::binary | std::ios::ate);
        CHECK(f.tellg() == std::streampos(12));
    }
    {
        std::wofstream f(name);
        f << L"gr\u00fc\u00df \u20ac " << 5;
    }
    {
        std::wifstream f(name);
        std::wstring s, t;
        int n = 0;
        CHECK(f >> s >> t >> n && s == L"gr\u00fc\u00df" && t == L"\u20ac" && n == 5);
    }
    std::remove(name.c_str());
    std::ifstream none(name);
    CHECK(!none && !none.is_open() && none.fail());
}
struct Comma : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '.'; }
    std::string do_grouping() const override { return "\3"; }
};
static void state()
{
    std::ostringstream o;
    o.imbue(std::locale(o.getloc(), new Comma));
    o << 1234567 << ' ' << 1234.5 << ' ' << 12;
    CHECK(o.str() == "1.234.567 1.234,5 12");
    std::istringstream i("1.234.567 2,5 1.2.3");
    i.imbue(o.getloc());
    int n = 0;
    double d = 0;
    CHECK(i >> n >> d && n == 1234567 && d == 2.5 && !(i >> n));
    std::istringstream e("x");
    e.exceptions(std::ios::failbit);
    bool thrown = false;
    try {
        e >> n;
    } catch (const std::ios_base::failure &f) {
        thrown = f.code() == std::io_errc::stream;
    }
    CHECK(thrown);
    const int k = std::ios_base::xalloc();
    o.iword(k) = 5;
    std::ostringstream p;
    p.copyfmt(o);
    CHECK(p.iword(k) == 5 && p.iword(k + 1) == 0);
    std::ios_base::fmtflags old = p.flags();
    p.setf(std::ios::hex, std::ios::basefield);
    p.flags(old);
    CHECK(p.flags() == old && (old & std::ios::dec));
    CHECK(std::isspace(' ', std::locale()) && std::toupper('a', std::locale::classic()) == 'A' && std::use_facet<std::ctype<char>>(std::locale()).is(std::ctype_base::digit, '5'));
    std::wostringstream w;
    w << L"wide " << 1.5 << ' ' << "narrow" << std::endl;
    CHECK(w.str() == L"wide 1.5 narrow\n");
    std::ostream null(nullptr);
    null << 1;
    CHECK(null.bad());
}
struct Upper : std::streambuf {
    std::string got;
    int overflow(int c) override
    {
        got += static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
        return c;
    }
};
struct Point {
    int x;
};
static std::ostream &operator<<(std::ostream &o, const Point &p)
{
    return o << '(' << p.x << ')';
}
static struct Early { // (the streams are there before this)
    Early() { std::cout << "early "; }
} early;
int main()
{
    numbers();
    reading();
    strings();
    files();
    state();
    Upper u;
    std::ostream(&u) << "shout " << Point{3} << std::flush;
    CHECK(u.got == "SHOUT (3)");
    std::cout << "late" << std::endl;
    std::cerr << "";
    std::clog << "";
    std::printf("ok\n");
    return bad;
}
