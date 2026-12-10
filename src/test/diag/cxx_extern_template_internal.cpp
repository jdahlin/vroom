/* diag-differs: clang names the template */
template <class T> static void f() {}
extern template void f<char>();
