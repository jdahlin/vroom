/* diag-flags: -std=c++14 */
/* diag-differs: clang names the template */
/* A variable template's template-id is no type. */
struct S {
    template <class T> static int a;
};
template <class T> void f()
{
    typename T::template a<int> x;
}
template void f<S>();
