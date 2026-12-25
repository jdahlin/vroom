/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct]/2, [dcl.spec.auto]: trailing-return-types wrong or not yet */
auto a();
int b() -> int;
auto c(int x) -> decltype(x);
struct S {
    auto d() { return 1; }
};
