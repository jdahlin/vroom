/* cxx-run-flags: -fexceptions */
// [class.dtor]/13: a throwing destructor of a class with virtual bases: the
/* cxx-run-symbols-differ: the direct builder names its LSDA and personality reference differently */
// subobjects and virtual bases are still destroyed, in order (complete
// object destructor)
extern "C" int printf(const char *, ...);
int order = 0;
struct V { int id; V(int i) : id(i) {} ~V() { order = order * 10 + id; } };
struct M { ~M() { order = order * 10 + 3; } };
struct D : virtual V { M m; D() : V(1) {} ~D() noexcept(false) { order = order * 10 + 2; throw 7; } };
struct E : D { E() : V(5) {} ~E() noexcept(false) { order = order * 10 + 4; } };
int main()
{
    int caught = 0;
    try { D d; } catch (int v) { caught = v; }
    printf("%d %d\n", caught, order);
    order = 0;
    try { E e; } catch (int v) { caught += v; }
    printf("%d %d\n", caught, order);
}
