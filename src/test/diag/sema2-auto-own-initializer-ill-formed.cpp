/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.spec.auto]/11, a deduced variable named in its own
   initializer; [dcl.spec.auto]/7, the type that replaces auto in each
   declarator; on clang's lines and with its messages */
int x = 4;
int global = 0;
int same_name()
{
    auto x = x;
    return x;
}
int undeclared()
{
    auto y = y;
    return y;
}
int qualified()
{
    auto x = ::x;
    return x;
}
int unevaluated()
{
    auto x = sizeof(x);
    return x;
}
auto a = 1, *b = &global;
auto c = &global, *d = &global;
const auto e = 1, *f = &e;
auto &g = global, *h = &global;
