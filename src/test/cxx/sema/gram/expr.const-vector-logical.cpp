// [ext:gnu_vector_size], [expr.const]: logical && and || on GNU vectors
// evaluate lane-by-lane to 1 or 0 in constant expressions.
typedef signed char FourChars __attribute__((vector_size(4)));
typedef float FourFloats __attribute__((vector_size(16)));

constexpr auto ci = FourChars{5, 0, 6, 0} && FourChars{5, 5, 0, 0};
static_assert(ci[0] == 1 && ci[1] == 0 && ci[2] == 0 && ci[3] == 0, "");

constexpr auto co = FourChars{5, 0, 6, 0} || FourChars{5, 5, 0, 0};
static_assert(co[0] == 1 && co[1] == 1 && co[2] == 1 && co[3] == 0, "");

constexpr auto fi = FourFloats{5.0f, 0.0f, 6.0f, 0.0f} && FourFloats{5.0f, 5.0f, 0.0f, 0.0f};
static_assert(fi[0] == 1 && fi[1] == 0 && fi[2] == 0 && fi[3] == 0, "");

constexpr auto fo = FourFloats{5.0f, 0.0f, 6.0f, 0.0f} || FourFloats{5.0f, 5.0f, 0.0f, 0.0f};
static_assert(fo[0] == 1 && fo[1] == 1 && fo[2] == 1 && fo[3] == 0, "");
