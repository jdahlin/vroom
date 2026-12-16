/* [temp.class.spec]: [impl.clang] a class instantiated before the partial specialization's definition does not get it, one with a template template parameter neither */
/* cxx-run-flags: -std=c++17 */
template <class> struct B {};
template <class T> struct A {
    template <template <class> class TT, class U> static constexpr int v = 0;
};
int s = sizeof(A<int>);
template <class T>
template <template <class> class TT, class U>
constexpr int A<T>::v<TT, U *> = 1;
int main() { return A<int>::v<B, int *> * 2 + A<char>::v<B, int *> != 1; }
