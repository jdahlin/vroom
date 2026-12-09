/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: the direct builder names its LSDA and personality reference differently */
// [class.dtor]/13, [except.ctor]: a throwing subobject destructor: the later
// subobjects are destroyed on the pad, then the exception leaves
extern "C" int printf(const char *, ...);
int order = 0;
struct M { ~M() noexcept(false) { order = order * 10 + 3; throw 5; } };
struct N { ~N() { order = order * 10 + 4; } };
struct D { N n; M m; N k; ~D() noexcept(false) { order = order * 10 + 2; } };
struct A { M a[1]; ~A() noexcept(false) {} };
int main()
{
    int caught = 0;
    try { D d; } catch (int v) { caught = v; }
    printf("%d %d\n", caught, order);
    order = 0;
    try { A a; } catch (int v) { caught += v; }
    printf("%d %d\n", caught, order);
}
