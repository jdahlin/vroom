// [ext:gnu_vector_size], [expr.const]: unary minus on floating-point GNU
// vectors negates each lane in constant expressions.
typedef float FourFloats __attribute__((vector_size(16)));

constexpr FourFloats a = {12.0f, 17.0f, -1.0f, -2.5f};
constexpr auto b = -a;
static_assert(b[0] == -12.0f && b[1] == -17.0f && b[2] == 1.0f && b[3] == 2.5f, "");
