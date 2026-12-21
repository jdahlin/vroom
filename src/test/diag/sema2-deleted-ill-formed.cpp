/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.fct.def.delete] a deleted function referred to, called or
   redeclared as deleted, on clang's lines and with its notes */
void f(int) = delete;
void f(double);
void f(int, int);
void f(char *);
void h();
void h() = delete;
void k() = delete;
void (*p)() = k;
struct S {
    void m(int) = delete;
    void m(long);
};
void call()
{
    f(1);
}
void member_call(S s)
{
    s.m(1);
}
