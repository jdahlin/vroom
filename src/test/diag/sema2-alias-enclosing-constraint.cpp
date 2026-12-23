/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [temp.alias]/2: an alias template's constraint and obligations
   that depend on the enclosing specialization, its own arguments
   concrete, are checked when the specialization is made */
template <class T, class U>
    requires(sizeof(T) == sizeof(U))
using Same = U;
template <class T> struct W {
    template <class U> using B = Same<T, U>;
    B<int> x;
};
W<char> w;

/* (a use of the alias requires it, the declaration alone does not) */
template <class T> struct Unused {
    template <class U> using B = Same<T, U>;
};
Unused<char> unused;
W<int> matching;
