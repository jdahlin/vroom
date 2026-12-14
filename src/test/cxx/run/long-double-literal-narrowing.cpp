// [conv.double]/1: a long double literal that no double holds, converted to
// double or float in a constant expression (libstdc++'s <numbers>: e_v<T>).
constexpr double a = double(2.718281828459045235360287471352662498L);
constexpr float b = (float)3.14159265358979323846L;
static_assert(a == 2.718281828459045235360287471352662498);
static_assert(b == 3.14159265358979323846f);

template <typename T>
inline constexpr T e_v = T(2.718281828459045235360287471352662498L);
static_assert(e_v<double> == a);
static_assert(e_v<float> == 2.71828182845904523536f);

int main()
{
    return !(e_v<double> == a);
}
