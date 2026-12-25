/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_type_traits]: the operands a trait does not take */
struct Later;
void variable(int n)
{
    int a[n];
    (void)__is_bounded_array(decltype(a));
    (void)__is_unbounded_array(int[n]);
    (void)__is_layout_compatible(int[2], int[n]);
}
bool a = __is_layout_compatible(Later[2], int);
bool b = __is_constructible(Later[2]);

/* an error in a constraint too, not one that fails its substitution */
template <class B, class D>
concept Of = __is_base_of(B, D);
struct Base;
bool c = Of<Base, Later>;

enum Truth : bool {};
using D = __make_signed(Truth);
using E = __make_unsigned(unsigned _BitInt(1));
using F = __make_signed(const bool);
