/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [abi:class-types]: an empty subobject past a class's data raises sizeof;
   [impl.clang]: what comes after the class as a base or as an overlapping
   member is after that byte too, though the data size is before it */
#include <stddef.h>

struct E {};
struct M {
    M() {}
    char a = 1;
    [[no_unique_address]] E first;
    [[no_unique_address]] E second;
};
struct Derived : M {
    char b = 2;
};
struct Overlapping {
    [[no_unique_address]] M m;
    char b = 2;
};
static_assert(sizeof(M) == 2);
static_assert(offsetof(Derived, b) == 2 && sizeof(Derived) == 3);
static_assert(offsetof(Overlapping, b) == 2 && sizeof(Overlapping) == 3);

int main()
{
    Derived d;
    Overlapping o;
    return d.a == 1 && d.b == 2 && o.m.a == 1 && o.b == 2 ? 0 : 1;
}
