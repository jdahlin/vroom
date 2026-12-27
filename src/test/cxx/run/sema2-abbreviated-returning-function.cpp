// [dcl.fct]/18: an abbreviated function template that returns a pointer to a
// function, or a reference to an array
#include <stdio.h>
int twice(int x) { return 2 * x; }
int pair[2] = {3, 4};
int (*pointer(auto x))(int) { printf("%zu\n", sizeof(x)); return twice; }
int (*several(auto x, auto... y))(int) { printf("%zu %zu\n", sizeof(x), sizeof...(y)); return twice; }
int (&array(auto x))[2] { printf("%zu\n", sizeof(x)); return pair; }
int (parenthesized)(auto x) { return sizeof(x); }
template <class T> int (*headed(T t, auto x))(int) { printf("%zu %zu\n", sizeof(t), sizeof(x)); return twice; }
struct S {
    int (*member(auto x))(int) { printf("%zu\n", sizeof(x)); return twice; }
};
int main() {
    printf("%d\n", pointer('c')(1));
    printf("%d\n", several((short)1, 2, 3)(2));
    printf("%d\n", array(1.0)[1]);
    printf("%d\n", parenthesized('c'));
    printf("%d\n", headed('c', 1.0)(3));
    printf("%d\n", S().member((short)1)(4));
}
