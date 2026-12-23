#pragma GCC system_header
template <class T> struct Limits {
    static T low() { return -1; }
    static constexpr T top = -1;
};
inline unsigned char narrows() { return 300; }
inline int compares(int a)
{
    a == 1;
    return a / 0;
}
struct Pair {
    int a, b;
};
inline Pair overrides() { return Pair{.a = 1, .a = 2}; }
void told() __attribute__((diagnose_if(true, "told", "warning")));
inline void calls() { told(); }
