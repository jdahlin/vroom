/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct], [over.load], [dcl.fct.def.general]: what parameters may not
   do */
int a(void x);              /* /4: a named void parameter */
int b(int, void);           /* /4: void beside another */
int c(int p, int p);        /* two parameters of one name */
int d(int);
long d(int);                /* [over.load]/2.1 */
struct S;
int e(S s)                  /* [dcl.fct.def.general]/2 */
{
    return 0;
}
struct T {
    int m(int);
    int m(int);             /* [class.mem]/5 */
};
int thrice(int p, int p, int p); /* each reported once */
int tagged(struct s *p, int s);  /* a class of the name is no parameter */
