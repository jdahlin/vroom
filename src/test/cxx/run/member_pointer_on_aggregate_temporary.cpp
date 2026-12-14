// .* and ->* on an aggregate prvalue: its temporary materialized
struct A { int x; int y; };
struct D { int x; ~D() { ++count; } static int count; };
int D::count = 0;
D make() { return D{4}; }
A makeA() { return A{1, 2}; }
int main() {
    int A::*px = &A::x;
    int A::*py = &A::y;
    int r = makeA().*py + (A{3, 4}).*px;
    int D::*pd = &D::x;
    r += make().*pd;
    return r == 2 + 3 + 4 && D::count == 1 ? 0 : 1;
}
