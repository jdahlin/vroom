/* [temp.inst]/3: a member template's declaration is substituted with its
   class, its non-type parameters' types among it */
/* diag-vxx-flags: -std=c++20 -fsema2 */
template <class T> struct M {
    template <typename T::type> static void f(int);
};
M<int> m;
/* [temp.arg.nontype]: and a placeholder type the argument does not fit */
template <auto *P> struct S {};
S<1> s;
