// [temp.mem]/1, [temp.inst]/7: a static data member template of unknown
// bound used before its out-of-class definition: the specialization is
// defined (emitted) by that definition, with its bound.
/* cxx-run-flags: -std=c++14 */
#include <stdio.h>
template <typename T> struct A {
    template <typename U> static T x[];
};
int *early = A<int>::x<char>;
template <typename T> template <typename U> T A<T>::x[sizeof(U) + 2] = {7, 8};
int main() {
    printf("%d %d %d %d\n", (int)(sizeof(A<int>::x<char>) / sizeof(int)), early[0], early[1], early[2]);
    early[2] = 5;
    printf("%d\n", A<int>::x<char>[2]);
    return 0;
}
