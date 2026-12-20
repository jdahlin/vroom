/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.class], [temp.param], [temp.local]: what a class template may not
   do */
template <class T> struct A {
};
template <class T> struct A {   /* [basic.def.odr] */
};
template <class T = int, class U> struct B; /* [temp.param]/14 */
template <class C> struct C;   /* [temp.local]/6 */
int d;
template <class T> struct d;   /* [basic.scope.declarative] */
