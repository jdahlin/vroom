/* diag-vxx-flags: -std=c++20 -fsema2 */
/* a member whose declaration was refused is looked up in the pattern the
   class was instantiated from: the primary's or the partial's, not the
   other's */
template <class T> struct S {
    typedef int __attribute__((matrix_type(2, 2))) primary_only;
};
template <class T> struct S<T *> {
    typedef int __attribute__((matrix_type(2, 2))) partial_only;
};
int a() { return S<int>::primary_only(); }
int b() { return S<int *>::partial_only(); }
int c() { return S<int>::partial_only; }
int d() { return S<int *>::primary_only; }
