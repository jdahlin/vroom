/* [dcl.fct.default]/6: a member function of a class template takes its
   default arguments on its declaration in the template only */
/* diag-vxx-flags: -std=c++20 -fsema2 */
template <class T> struct S {
    void f(int);
};
template <class T> void S<T>::f(int = 0)
{
}
