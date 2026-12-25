/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [expr.log.and], [expr.cond] operands no conversion makes valid,
   on clang's lines and with its messages */
struct S {
    int x;
};
S s;
void f();
bool a = s.x && f();
int b = 1 ? s.x : f();
enum class Scoped { a };
enum class Other { b };
/* [expr.arith.conv]/1.1: a scoped enumeration with another type */
void scoped_left(bool b)
{
    auto x = b ? Scoped::a : 1;
}
void scoped_right(bool b)
{
    auto y = b ? 1 : Scoped::a;
}
void scoped_two(bool b)
{
    auto z = b ? Scoped::a : Other::b;
}
void scoped_same(bool b)
{
    auto w = b ? Scoped::a : Scoped::a;
}
