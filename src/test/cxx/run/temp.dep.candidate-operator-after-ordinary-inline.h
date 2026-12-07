// (included by the .cpp: an inline function of a header is analysed only
// when used)
namespace n {
struct R {
    int v;
};
struct C {
    enum Flag : unsigned long { A = 1, B = 2 };
    int young() const
    {
        constexpr unsigned long mask = A | B;
        return mask;
    }
};
R operator|(C::Flag, C::Flag);

enum E { X = 4, Y = 8 };
inline int free_function()
{
    int mask = X | Y;
    return mask;
}
R operator|(E, E);

// declared before the function that needs them, or by its class
struct D {
    enum Flag { A = 1, B = 2 };
    friend int operator|(Flag, Flag) { return 7; }
    int friendly() const { return A | B; }
};

enum F { P = 1, Q = 2 };
constexpr int operator|(F, F) { return 99; }
struct Defaulted {
    int x = P | Q;
};
inline int default_member() { return Defaulted{}.x; }

template <class T> auto sum(T a) -> decltype(a + a) { return a + a; }
enum G { G1 = 1 };
inline int template_signature() { return sum(G1); }
} // namespace n
