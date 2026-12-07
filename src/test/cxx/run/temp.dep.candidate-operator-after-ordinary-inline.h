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
} // namespace n
