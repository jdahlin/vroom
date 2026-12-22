/* cxx-run-flags: -std=c++20 -fsema2 */
/* [abi:class-types], [class.bit]: the same classes as Microsoft's compiler
   lays them out (run/sema2-bit-field-layouts): clang's for
   x86_64-pc-windows-msvc, and pointers to members of its sizes */
extern "C" int printf(const char *, ...);
extern "C" void *memset(void *, int, decltype(sizeof 0));

enum Small : char { s0 };
enum Wide : long long { w0 };
/* unnamed ones pad, one of width zero ends the unit */
struct Padded { int a : 3; int : 5; int b : 4; int : 0; int c : 2; };
struct Split { char c; int : 0; char d : 3; int e; };
struct Mixed { char a : 3; int b : 5; short c : 7; long long d : 11; bool e : 1; };
struct Same { int a : 3; unsigned b : 4; long c : 5; };
struct Enums { Small a : 3; Wide b : 40; Wide c : 30; };
union Overlaid { char c; int : 5; short s : 9; int e; };
#pragma pack(push, 1)
struct Packed1 { char c; int a : 7; int b : 30; long long d : 12; };
#pragma pack(pop)
#pragma pack(push, 2)
struct Packed2 { char c; long long : 34; unsigned long long d : 22; short e : 9; };
#pragma pack(pop)
/* bases: an empty one, a class of bit-fields, one with a virtual table
   pointer after one without */
struct Empty {};
struct Bits { short low : 5; char c; };
struct Virtual { int v : 9; virtual int get() { return v; } };
struct Derived : Empty, Bits { short high : 3; char last : 2; };
struct Both : Bits, Virtual { unsigned own : 6; };
struct Own : Bits { int n : 3; virtual int get() { return n; } };
struct alignas(32) Aligned { int a : 3; virtual void f() {} int b : 4; };
/* [temp.dep.constexpr]: widths and types that depend */
template <class T, int N> struct Templated { T : N; T x : N + 1; char c; };
template <class T> struct Wider : Templated<T, 3> { T y : 2; };

struct Base1 { int a; };
struct Base2 { int b; };
struct Multiple : Base1, Base2 {};
struct Holds { char c; int Base1::*p; char d; void (Base1::*f)(); char e; void (Multiple::*g)(); };
static_assert(sizeof(int Base1::*) == 4 && sizeof(void (Base1::*)()) == 8);
static_assert(sizeof(int Multiple::*) == 4 && sizeof(void (Multiple::*)()) == 16);
static_assert(sizeof(Holds) == 48);

template <class T> void dump(const char *name, const T &object)
{
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(&object);
    printf("%s %d %d:", name, static_cast<int>(sizeof(T)),
           static_cast<int>(alignof(T)));
    for (unsigned i = 0; i < sizeof(T); i++)
        printf(" %02x", bytes[i]);
    printf("\n");
}
/* one object's bytes, zero but for what is set in it */
#define SHOW(T, ...)                                                        \
    do {                                                                    \
        alignas(32) static unsigned char storage[sizeof(T)];                \
        T &o = *reinterpret_cast<T *>(storage);                             \
        memset(storage, 0, sizeof storage);                                 \
        __VA_ARGS__;                                                        \
        dump(#T, o);                                                        \
    } while (0)

Padded initialized{1, 2, 1};
constexpr Padded constant{3, 4, 1};
static_assert(constant.a == 3 && constant.b == 4 && constant.c == 1);
Templated<int, 3> made{2, 'a'};

static int reads()
{
    Padded copy = initialized;
    copy.b += 3;
    if (copy.a != 1 || copy.b != 5 || copy.c != 1)
        return 1;
    Wider<short> wider{};
    wider.x = 5;
    wider.y = 1;
    wider.c = 'b';
    return wider.x == 5 && wider.y == 1 && wider.c == 'b' && made.x == 2 ? 0 : 2;
}

int main()
{
    SHOW(Padded, o.a = -1, o.b = -1, o.c = -1);
    SHOW(Split, o.c = 1, o.d = -1);
    SHOW(Mixed, o.b = -1, o.d = -1, o.e = true);
    SHOW(Mixed, o.a = -1, o.c = -1);
    SHOW(Same, o.a = -1, o.c = -1);
    SHOW(Enums, o.a = static_cast<Small>(3), o.c = static_cast<Wide>(-1));
    SHOW(Overlaid, o.s = -1);
    SHOW(Packed1, o.a = -1, o.d = -1);
    SHOW(Packed1, o.b = -1);
    SHOW(Packed2, o.d = -1);
    SHOW(Packed2, o.c = 1, o.e = -1);
    SHOW(Derived, o.low = -1, o.high = -1, o.last = -1);
    SHOW(Both, o.low = -1, o.v = -1, o.own = -1);
    SHOW(Own, o.low = -1, o.n = -1);
    SHOW(Aligned, o.a = -1, o.b = -1);
    typedef Templated<long long, 7> Long;
    SHOW(Long, o.x = -1, o.c = 1);
    dump("initialized", initialized);
    dump("made", made);
    return reads();
}
