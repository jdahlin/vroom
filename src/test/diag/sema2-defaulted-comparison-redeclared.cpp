/* diag-vxx-flags: -std=c++20 -fsyntax-only -fsema2 */
/* [class.compare.default], [dcl.fct.def.default]/5: a comparison defaulted in its class and declared again
   after it is defined (clang 23 takes the last declaration for its only one) */
struct A {
    int n;
    friend constexpr bool operator==(const A &, const A &) = default;
};
constexpr bool operator==(const A &, const A &) noexcept;
static_assert(A{1} == A{1});
static_assert(A{1} == A{2});
