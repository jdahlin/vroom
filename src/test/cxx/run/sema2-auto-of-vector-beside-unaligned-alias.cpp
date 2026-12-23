/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes]: auto of vector arithmetic on braced operands, where
   another typedef-name gives the vector type another alignment */
typedef float Vector __attribute__((vector_size(16)));
typedef float Unaligned __attribute__((vector_size(16), aligned(1)));

int main()
{
    Vector a{2, 4, 6, 8};
    auto q = Vector{16, 16, 16, 16} / a;
    auto s = a + a;
    auto n = a != Vector{2, 0, 6, 0};
    Unaligned u{};
    return q[0] + q[3] + s[1] + n[1] - n[0] + u[0] != 17;
}
