/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.inline] where the inline specifier may not appear, on
   clang's lines */
struct S {
    inline int a;                   /* [dcl.inline]/1: a non-static member */
    inline int b : 3;               /* a bit-field */
};
void g(inline int x);               /* [dcl.inline]/4: a parameter */
void f() {}
inline void f();                    /* [dcl.inline]/5 */
int h()
{
    inline int y = 0;               /* [dcl.inline]/4: block scope */
    return y;
}
inline int main()                   /* [basic.start.main]/3 */
{
    return 0;
}
