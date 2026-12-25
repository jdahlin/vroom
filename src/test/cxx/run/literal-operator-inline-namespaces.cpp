// [lex.ext]/2: the literal operators unqualified lookup finds are those of
// both inline namespaces, also from a body analysed after its class or an
// instantiation (WebKit's 0_s and "x"_s)
namespace W {
struct text { const char *s; };
struct seconds { double d; };
inline namespace A {
constexpr seconds operator""_s(long double d) { return {static_cast<double>(d)}; }
constexpr seconds operator""_s(unsigned long long d) { return {static_cast<double>(d)}; }
}
inline namespace B {
constexpr text operator""_s(const char *s, decltype(sizeof(0))) { return {s}; }
}
struct timer {
    seconds after = 4_s;
    int length() const { return static_cast<int>((3_s).d + (1.0_s).d); }
    char name() const { return "a"_s.s[0]; }
};
template <class T> int twice(T) { return static_cast<int>((2_s).d) * 2; }
}
using namespace W::A;
using namespace W::B;

struct outside {
    char name() const { return "b"_s.s[0]; }
};

int main()
{
    W::timer t;
    if (t.length() != 4 || t.name() != 'a' || t.after.d != 4)
        return 1;
    if (W::twice(1) != 4 || outside().name() != 'b')
        return 2;
    return 0;
}
