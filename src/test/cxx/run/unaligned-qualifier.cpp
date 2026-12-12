// [ext:microsoft_unaligned] __unaligned is part of the type: overloads on it
// are distinct functions, mangled with the vendor qualifier U11__unaligned
// before K (_Z1gPU11__unalignedKi), clang's names.
/* cxx-run-flags: -fms-extensions */
#include <stdio.h>
int f(int *p) { return *p; }
int f(__unaligned int *p) { return *p + 100; }
int g(const __unaligned int *p) { return *p + 1000; }
int h(__unaligned int *a, __unaligned int *b) { return *a + *b; }
template <class T> int t(T p) { return *p + 10000; }
struct S {
    int v;
    int m() __unaligned { return v; }
    int n() const __unaligned { return v + 1; }
};
int main()
{
    int x = 1;
    __unaligned int *u = &x;
    S s = {5};
    __unaligned S *us = &s;
    int sum = f(&x) + f(u) + g(u) + h(u, u) + t(u) + us->m() + us->n();
    printf("%d\n", sum);
    return sum != 1 + 101 + 1001 + 2 + 10001 + 5 + 6;
}
