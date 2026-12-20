/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T8b: function types, on clang's lines */
int a(int g(int));
void a(int (int));
int b(int (int));
void b(int g(const int x));
void c(int g()[2]);                /* [dcl.fct]/11 */
void d(int g(int x, int x));       /* [basic.scope.declarative]/4 */
