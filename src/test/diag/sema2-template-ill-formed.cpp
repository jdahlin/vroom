/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.pre], [temp.param], [temp.local]: what a template-declaration may
   not do */
template <class T, class T> int a();           /* [temp.local]/6 */
template <class b> int b();                    /* [temp.local]/6 */
template <class T> int c, d;                   /* [temp.pre]/5: kept as tokens */
template <class T = int, class U> int e;       /* [temp.param]/14 */
template <class T = int> int f();
template <class T = int> int f();              /* [temp.param]/15 */
template <class T> int g()
{
    return 0;
}
template <class T> int g()                     /* [basic.def.odr] */
{
    return 0;
}
int h;
template <class T> int h;                      /* [basic.scope.declarative] */
