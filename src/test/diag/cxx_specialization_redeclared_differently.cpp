/* diag-differs: clang words it by what differs */
template <class T> void f(T) throw();
template <> void f(int) throw();
template <> void f(int);
