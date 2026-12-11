// [class.virtual]/8 (CWG1250): an overrider returning a pointer to the same
// class with less cv-qualification is covariant; the call through the base
// returns the overrider's pointer unchanged
#include <stdio.h>
struct Incomplete;
struct Base {
    virtual const Incomplete *meow() = 0;
    virtual ~Base() {}
};
struct Derived : Base {
    Incomplete *p;
    virtual Incomplete *meow() { return p; }
};
struct Incomplete { int v; };
int main() {
    Incomplete i = {7};
    Derived d;
    d.p = &i;
    Base &b = d;
    const Incomplete *r = b.meow();
    printf("%d\n", r->v);
    return r != &i;
}
