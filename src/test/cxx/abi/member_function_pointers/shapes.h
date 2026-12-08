struct A {
    int a = 1;
    int get(int x);
    virtual int who(int x);
};
struct B {
    int b = 5;
    virtual int own(int x);
};
struct D : A, B {
    int who(int x) override;
    int own(int x) override;
};
using FA = int (A::*)(int);
using FD = int (D::*)(int);
FA pick(int n);
FD pick_second(int n);
int apply(D *d, FD f, int x);
bool same(FA x, FA y);
bool set(FA x);
