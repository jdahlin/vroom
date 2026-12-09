// [ext:gnu_attributes] no_instrument_function and no_stack_protector on
// function templates and member functions
#include <stdio.h>
template <class T> __attribute__((no_instrument_function)) T one(T x)
{
    return x;
}
template <class T> __attribute__((no_stack_protector)) T two(T x) { return x; }
struct S {
    __attribute__((no_instrument_function, no_stack_protector)) int f()
    {
        return 3;
    }
};

struct Q {
    int f();
};
__attribute__((no_instrument_function, no_stack_protector)) int Q::f()
{
    return 4;
}

int main()
{
    if (Q().f() != 4)
        return 1;
    printf("%d %d %d\n", one(1), two(2), S().f());
}
