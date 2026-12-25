/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.type.auto.deduct] a variable's auto that deduces no type, on
   clang's lines and with its messages */
auto a = 1, b = 2.0;
auto c;
auto *e = 1;
void v();
auto w = v();
