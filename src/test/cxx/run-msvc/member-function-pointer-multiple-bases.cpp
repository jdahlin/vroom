// [msvc.layout.memptr] pointers to member functions of a class with two bases: a function and a this adjustment (16 bytes); conversions to and from a base, virtual functions, equality. Output checked against cl.
extern "C" int printf(const char*, ...);
struct A { int pad = 7; int geta() const { return pad; } virtual int va() { return 1; } };
struct B { int v = 5; int get() const { return v; } virtual int vb() { return v + 20; } };
struct E : A, B { int w = 9; int vb() override { return 99; } };
int main() {
    E e;
    int (E::*g)() const = &E::get;
    int (E::*h)() const = &E::geta;
    int (B::*bg)() const = &B::get;
    int (E::*g2)() const = bg;
    int (E::*v)() = &E::vb;
    int (B::*vbp)() = &B::vb;
    int (E::*v2)() = vbp;
    printf("%d %d %d %d %d %d\n", (e.*g)(), (e.*h)(), (e.*g2)(), (e.*v)(), (e.*v2)(), g == g2);
    printf("%d %d\n", (int)sizeof g, h == g);
    return 0;
}
