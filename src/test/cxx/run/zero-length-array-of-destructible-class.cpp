// [ext:gnu_zero_length_array]: a zero-length array member of a class with
// a destructor has no element to construct or destroy
#include <stdio.h>
static int destroyed;
struct Foo {
    int v;
    Foo(int x) : v(x) {}
    ~Foo() { destroyed++; }
};
struct Bar {
    int foo_count;
    Foo foos[0];
    Foo foos2[0][2];
    Bar() : foo_count(3) {}
    ~Bar() { foo_count = 0; }
};
int main() {
    {
        Bar b;
        if (b.foo_count != 3)
            return 1;
    }
    printf("%d %d\n", destroyed, (int)sizeof(Bar));
    return destroyed != 0;
}
