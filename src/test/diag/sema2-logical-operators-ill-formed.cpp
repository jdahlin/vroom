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
