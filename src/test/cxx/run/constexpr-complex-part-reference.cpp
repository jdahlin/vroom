// A constexpr reference bound to __real or __imag of a constexpr complex
// variable designates that part (clang's constant-expression-cxx11.cpp
// ComplexConstexpr).
constexpr _Complex double c = {1, 2};
constexpr const double &re = __real c;
constexpr const double &im = __imag c;
static_assert(&re + 1 == &im, "");
static_assert(re == 1.0 && im == 2.0, "");
constexpr const double *p = &re;
static_assert(p[1] == 2.0, "");

int main()
{
    if (re != 1.0 || im != 2.0 || p[1] != 2.0)
        return 1;
    return 0;
}
