/* diag-flags: -std=c++98 */
/* diag-differs: clang reports at the default argument, with the call in a
   note */
/* [temp.inst]/5: a call that needs a default argument whose instantiation
   fails for the specialization is ill-formed */
struct N {
    N(int);
};
template <class T> struct X {
    void operator()(T = T()) {}
};
void use(X<int> i, X<N> n)
{
    i();
    i(1);
    n(1);
    n();
}
