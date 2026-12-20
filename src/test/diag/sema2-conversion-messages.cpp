/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: clang's messages for a return and an argument with no
   conversion, and -Wconstant-conversion of a named constant, a return
   and an argument */
int *p;
int r() { return p; }
int f(int);
int c() { return f(p); }
const int k = 300;
char from_named = k;
unsigned char returned() { return 300; }
int g(unsigned char);
int h() { return g(300); }
bool no_warning = 2;
const unsigned long long big = 18446744073709551615u;
long long minus_one = big;
