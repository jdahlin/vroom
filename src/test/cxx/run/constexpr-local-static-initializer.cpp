// [expr.const]/5.8, [basic.def.odr]/4: a local constexpr variable read in a static local's initializer is its value (no object)
typedef unsigned uint32_t;
enum : unsigned { Inv = ~0u, A = 1 };
int f(int i)
{
    constexpr uint32_t Invalid = uint32_t(Inv) & 3;
    static const uint32_t T[2] = {
        (uint32_t(A) << 0) | (uint32_t(Invalid) << 2),
        (uint32_t(Invalid) << 4),
    };
    return T[i];
}
int main() { return f(0) == 13 && f(1) == 48 ? 0 : 1; }
