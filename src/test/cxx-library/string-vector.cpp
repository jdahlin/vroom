// <string>, <string_view>, <vector>, <stdexcept> and <exception> of headers/cxx.  The exit status is the number of the
// first check that fails.
#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#define CHECK(...)                                                                                                     \
    if (!(__VA_ARGS__))                                                                                                \
    return __LINE__ % 255 + 1

using namespace std::literals;

namespace
{

int alive = 0;
int throw_at = -1; // the copy that throws

struct Counted {
    int value;
    Counted(int v = 0) : value(v) { ++alive; }
    Counted(const Counted &o) : value(o.value)
    {
        if (throw_at >= 0 && throw_at-- == 0)
            throw value;
        ++alive;
    }
    Counted &operator=(const Counted &) = default;
    ~Counted() { --alive; }
    bool operator==(const Counted &o) const { return value == o.value; }
};

// an allocator with a state and a pointer of its own, which counts what it does
struct Ledger {
    long bytes = 0, objects = 0;
};
template <class T> struct Counting {
    using value_type = T;
    Ledger *ledger;
    explicit Counting(Ledger *l) : ledger(l) {}
    template <class U> Counting(const Counting<U> &o) : ledger(o.ledger) {}
    T *allocate(std::size_t n)
    {
        ledger->bytes += long(n * sizeof(T));
        return static_cast<T *>(::operator new(n * sizeof(T)));
    }
    void deallocate(T *p, std::size_t n)
    {
        ledger->bytes -= long(n * sizeof(T));
        ::operator delete(p);
    }
    template <class U, class... Args> void construct(U *p, Args &&...args)
    {
        ++ledger->objects;
        ::new (static_cast<void *>(p)) U(static_cast<Args &&>(args)...);
    }
    template <class U> void destroy(U *p)
    {
        --ledger->objects;
        p->~U();
    }
    friend bool operator==(const Counting &a, const Counting &b) { return a.ledger == b.ledger; }
    friend bool operator!=(const Counting &a, const Counting &b) { return a.ledger != b.ledger; }
};

int vectors()
{
    std::vector<int> v{1, 2, 3};
    v.push_back(v[0]);
    for (int i = 0; i < 100; i++)
        v.push_back(v.front()); // (an element of its own, also when it grows)
    CHECK(v.size() == 104 && v[103] == 1);
    v.resize(3);
    v.insert(v.begin() + 1, 9);
    v.insert(v.begin(), v.back());
    CHECK(v == std::vector<int>{3, 1, 9, 2, 3});
    v.insert(v.begin() + 2, 2, 7);
    const int more[] = {4, 5};
    v.insert(v.end() - 1, more, more + 2);
    CHECK(v == std::vector<int>{3, 1, 7, 7, 9, 2, 4, 5, 3});
    CHECK(*v.erase(v.begin() + 1, v.begin() + 4) == 9 && v.size() == 6);
    v.assign(4, 8);
    CHECK(v == std::vector<int>(4, 8) && v < std::vector<int>{9} && std::vector<int>{} < v);
    std::vector<int> moved = std::move(v);
    CHECK(v.empty() && moved.size() == 4);
    moved.reserve(50);
    CHECK(moved.capacity() >= 50);
    moved.shrink_to_fit();
    CHECK(moved.capacity() == 4);
    bool thrown = false;
    try {
        (void)moved.at(4);
    } catch (const std::out_of_range &) {
        thrown = true;
    }
    CHECK(thrown);

    {
        std::vector<Counted> c;
        for (int i = 0; i < 20; i++)
            c.emplace_back(i);
        c.insert(c.begin() + 3, c[10]);
        CHECK(c[3].value == 10 && c[4].value == 3 && c.size() == 21 && alive == 21);
        c.insert(c.begin() + 1, 3, Counted(77));
        CHECK(c[1].value == 77 && c[3].value == 77 && c[4].value == 1 && alive == 24);
        // a copy that throws while it grows leaves all as it was
        c.shrink_to_fit();
        throw_at = 5;
        try {
            c.push_back(Counted(5));
        } catch (int) {
            thrown = false;
        }
        CHECK(!thrown && c.size() == 24 && alive == 24 && c[23].value == 19);
        throw_at = 3;
        try {
            std::vector<Counted> d(c);
        } catch (int) {
            thrown = true;
        }
        CHECK(thrown && alive == 24);
        throw_at = -1;
        c.erase(c.begin(), c.begin() + 20);
        CHECK(alive == 4);
        c.resize(6);
        c.pop_back();
        CHECK(alive == 5);
    }
    CHECK(alive == 0);

    Ledger one, two;
    {
        std::vector<std::string, Counting<std::string>> a(Counting<std::string>{&one}), b(Counting<std::string>{&two});
        for (int i = 0; i < 10; i++)
            a.push_back("a string that is not a small one");
        CHECK(one.objects == 10 && one.bytes >= long(10 * sizeof(std::string)));
        b = std::move(a); // (not the same storage: moved one by one)
        CHECK(two.objects == 10 && b[9].size() == 32);
    }
    CHECK(one.bytes == 0 && one.objects == 0 && two.bytes == 0 && two.objects == 0);

    struct alignas(64) Wide {
        char c[64];
    };
    std::vector<Wide> wide(3);
    CHECK(reinterpret_cast<unsigned long>(wide.data()) % 64 == 0);
    std::vector<std::vector<int>> rows(3, std::vector<int>(2, 1));
    rows.push_back(rows[0]);
    CHECK(rows[3] == rows[0] && std::vector(rows.begin(), rows.end()) == rows);
    return 0;
}

int strings()
{
    std::string s = "abc";
    s += "def";
    s += 'g';
    CHECK(s == "abcdefg" && "abcdefg" == s && s != "abc" && s < "b" && "a" < s);
    for (int i = 0; i < 5; i++)
        s += s; // (its own characters)
    CHECK(s.size() == 7 * 32 && s.substr(7 * 31) == "abcdefg" && s.c_str()[s.size()] == 0);
    s.resize(7);
    s.insert(3, s);
    CHECK(s == "abcabcdefgdefg");
    s.replace(3, 7, "-");
    CHECK(s == "abc-defg");
    s.replace(0, 1, s.c_str() + 4, 4);
    CHECK(s == "defgbc-defg");
    s.erase(2, 2);
    CHECK(s == "debc-defg" && s.find("de") == 0 && s.find("de", 1) == 5 && s.rfind("de") == 5);
    CHECK(s.find('-') == 4 && s.find('!') == std::string::npos && s.find("") == 0 && s.find("", 9) == 9);
    CHECK(s.find_first_of("gc") == 3 && s.find_last_not_of("g") == 7 && s.find_first_not_of("deb") == 3);
    CHECK(s.compare(0, 2, "de") == 0 && s.compare("z") < 0);
    std::string small = "small", large(40, 'x');
    small.swap(large);
    CHECK(small == std::string(40, 'x') && large == "small");
    std::string moved = std::move(small);
    CHECK(small.empty() && moved.size() == 40);
    moved.shrink_to_fit();
    moved.resize(3);
    moved.shrink_to_fit();
    CHECK(moved.capacity() < 40 && moved == "xxx");
    CHECK("a" + std::string("b") + 'c' + "d"s + std::string(1, 'e') == "abcde");
    CHECK(std::string("0123456789abcde").size() == 15 && std::string("0123456789abcdef").capacity() >= 16);
    std::string from(std::string_view("view"));
    from = "other"sv;
    from.append("hello"sv, 1, 3).insert(from.begin(), '>');
    CHECK(from == ">otherell");
    const char list[] = {'x', 'y'};
    from.assign(list, list + 2);
    from.insert(from.end(), list, list + 2);
    CHECK(from == "xyxy" && std::string{'a', 'b'} == "ab" && std::string(5, '*') == "*****");
    CHECK(std::wstring(L"wide") + L"r" == L"wider" && std::u16string(20, u'x').size() == 20);

    CHECK(std::to_string(-42) == "-42" && std::to_string(18446744073709551615ull) == "18446744073709551615");
    CHECK(std::to_string(-9223372036854775807ll - 1) == "-9223372036854775808" && std::to_string(1.5) == "1.500000");
    std::size_t end = 0;
    CHECK(std::stoi("  12x", &end) == 12 && end == 4 && std::stod("2.5e1") == 25 && std::stoull("ff", nullptr, 16) == 255);
    int errors = 0;
    try {
        (void)std::stoi("x");
    } catch (const std::invalid_argument &) {
        ++errors;
    }
    try {
        (void)std::stoi("99999999999");
    } catch (const std::out_of_range &) {
        ++errors;
    }
    try {
        (void)s.substr(100);
    } catch (const std::logic_error &) {
        ++errors;
    }
    CHECK(errors == 3);

    std::string_view view = "the quick fox";
    view.remove_prefix(4);
    CHECK(view.substr(0, 5) == "quick" && view.find("fox") == 6 && view.find_last_of(' ') == 5 && view > "a"sv);
    CHECK(std::hash<std::string>()("quick") == std::hash<std::string_view>()(view.substr(0, 5)));
    CHECK(std::hash<std::string>()("quick") != std::hash<std::string>()("quicl"));
    return 0;
}

int exceptions()
{
    std::runtime_error first("first");
    {
        const std::runtime_error second(std::string("second"));
        first = second;
    }
    CHECK(first.what() == "second"sv);
    std::exception_ptr kept;
    CHECK(!kept && std::uncaught_exceptions() == 0);
    try {
        throw std::length_error("kept");
    } catch (...) {
        kept = std::current_exception();
    }
    const std::exception_ptr copy = kept;
    kept = nullptr;
    bool same = false;
    try {
        std::rethrow_exception(copy);
    } catch (const std::logic_error &e) {
        same = e.what() == "kept"sv;
    }
    CHECK(same);
    try {
        try {
            throw 7;
        } catch (...) {
            std::throw_with_nested(std::runtime_error("outer"));
        }
    } catch (const std::runtime_error &e) {
        try {
            std::rethrow_if_nested(e);
        } catch (int inner) {
            same = inner == 7;
        }
    }
    CHECK(same);
    return 0;
}

#if __cplusplus >= 202002L
constexpr int in_a_constant()
{
    std::vector<int> v;
    for (int i = 0; i < 10; i++)
        v.push_back(i);
    v.insert(v.begin() + 2, 50);
    v.erase(v.begin());
    std::vector<int> w = v;
    w.resize(20);
    std::string s = "abc";
    for (int i = 0; i < 5; i++)
        s += s;
    s.replace(1, 2, "xyz");
    return w[1] + int(w.size()) + int(s.size()) + int(s.find("xyz"));
}
static_assert(in_a_constant() == 50 + 20 + 97 + 1);
constexpr bool erases()
{
    std::vector<int> v{1, 2, 3, 2};
    return std::erase(v, 2) == 2 && v == std::vector<int>{1, 3} && (v <=> std::vector<int>{1, 4}) < 0;
}
static_assert(erases());
static_assert("abc"sv.starts_with("ab") && (std::string("a") <=> std::string("b")) < 0);
#endif
static_assert("quick"sv.find('c') == 3 && "ab"sv < "b"sv && "ab"sv == "ab");

} // namespace

int main()
{
    if (int line = vectors())
        return line;
    if (int line = strings())
        return line;
    return exceptions();
}
