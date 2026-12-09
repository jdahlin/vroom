// [basic.start.static]/2: constant-initialized objects of scalars, arrays,
// plain classes, null pointers and addresses of objects and functions are
// emitted as bytes and relocations (PLAN-cxx-emit.md U3).
int g = 5;
int h[4] = {1, 2, 3, 4};
static int s = 6;
int f() { return 7; }
struct Plain {
    int x;
    char c;
    double d;
    short v[3];
};
struct Pointers {
    int *p;
    int (*fn)();
    const char *none;
};
Plain plain = {1, 'a', 2.5, {1, 2}};
Plain zeroed = {};
float fl = 1.5f;
double db[2][2] = {{1, 2}, {3}};
char text[4] = {1, 2};
int *to_g = &g;
int *to_array = h;
int *to_static = &s;
int (*to_f)() = &f;
int (*to_f2)() = f;
Pointers pointers = {&g, f, nullptr};
int *null_pointer = nullptr;
int *table[3] = {&g, &s, nullptr};

struct Base {
    int a;
    char b;
};
struct Derived : Base {
    short c;
    double d;
};
struct Empty {};
struct Mixed : Empty, Base {
    int z;
};
Derived derived = {{1, 2}, 3, 4.5};
Mixed mixed = {{}, {5, 6}, 7};

struct Dyn {
    int a;
    constexpr Dyn(int x) : a(x) {}
    virtual int f() const { return a; }
};
struct DynDerived : Dyn {
    int b;
    constexpr DynDerived(int x, int y) : Dyn(x), b(y) {}
    int f() const override { return b; }
};
struct Plain2 {
    int z;
};
struct DynMixed : Plain2, Dyn {
    int q;
    constexpr DynMixed(int x, int y, int z) : Plain2{x}, Dyn(y), q(z) {}
    int f() const override { return q; }
};
constexpr Dyn dyn(1);
constexpr DynDerived dyn_derived(2, 3);
DynMixed dyn_mixed(4, 5, 6);
Dyn dyn_array[2] = {Dyn(7), Dyn(8)};

union Number {
    int i;
    double d;
    char c[3];
};
Number number_i = {1};
Number number_d = {.d = 2.5};
Number number_zero = {};
Number numbers[2] = {{4}, {.d = 3.0}};

int main()
{
    if (number_i.i != 1 || number_d.d != 2.5 || number_zero.i != 0 ||
        numbers[0].i != 4 || numbers[1].d != 3.0)
        return 11;
    if (dyn.f() != 1 || dyn_derived.f() != 3 || dyn_mixed.f() != 6 ||
        dyn_array[1].f() != 8 || static_cast<const Dyn &>(dyn_derived).f() != 3)
        return 10;
    if (derived.a != 1 || derived.b != 2 || derived.c != 3 || derived.d != 4.5)
        return 8;
    if (mixed.a != 5 || mixed.b != 6 || mixed.z != 7)
        return 9;
    if (plain.x != 1 || plain.c != 'a' || plain.d != 2.5 || plain.v[1] != 2 ||
        plain.v[2] != 0)
        return 1;
    if (zeroed.x != 0 || zeroed.d != 0 || fl != 1.5f)
        return 2;
    if (db[0][1] != 2 || db[1][0] != 3 || db[1][1] != 0)
        return 3;
    if (text[0] != 1 || text[1] != 2 || text[3] != 0)
        return 4;
    if (*to_g != 5 || to_array[2] != 3 || *to_static != 6 || to_f() != 7 ||
        to_f2() != 7)
        return 5;
    if (*pointers.p != 5 || pointers.fn() != 7 || pointers.none || null_pointer)
        return 6;
    if (*table[0] != 5 || *table[1] != 6 || table[2])
        return 7;
    return 0;
}
