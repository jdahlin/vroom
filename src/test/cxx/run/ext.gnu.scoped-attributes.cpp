// [ext.gnu] [dcl.attr.grammar]/6 gnu:: and __gnu__:: attributes in the
// standard's syntax mean what __attribute__((...)) does, and aligned changes
// layout as clang's does (the static_asserts are clang's answers): class
// heads, members, typedef-names, alias-declarations (libc++'s atomic_ref),
// a static data member's require_constant_initialization (cppgc's
// CageBaseGlobal) and always_inline on a qualified definition (V8's bigint).
struct [[gnu::aligned(32)]] A { int x; };
static_assert(alignof(A) == 32 && sizeof(A) == 32);
struct B { char c; [[__gnu__::__aligned__(16)]] int x; };
static_assert(sizeof(B) == 32);
struct C { char c; [[using gnu: packed]] int x; };
static_assert(sizeof(C) == 5);
struct [[gnu::packed]] D { char c; int x; };
static_assert(sizeof(D) == 5);
typedef int I16 [[gnu::aligned(16)]];
static_assert(alignof(I16) == 16);
using J16 [[__gnu__::__aligned__(16), __gnu__::__nodebug__]] = int;
static_assert(alignof(J16) == 16);
using K16 __attribute__((aligned(16))) = int;
static_assert(alignof(K16) == 16);
using L16 = K16;
static_assert(alignof(L16) == 16);
struct E { char c; J16 j; };
static_assert(sizeof(E) == 32);
template <class T> struct R {
  static constexpr int req = alignof(T) * 4;
  using A1 [[__gnu__::__aligned__(req), __gnu__::__nodebug__]] = T;
  typedef T A2 __attribute__((aligned(req)));
  typedef T A3 [[gnu::aligned(req)]];
  struct S { char c; A1 a; };
  struct S2 { char c; A2 a; };
  struct S3 { char c; A3 a; };
  A1 *p;
};
static_assert(sizeof(R<int>::S) == 32);
static_assert(sizeof(R<int>::S2) == 32);
static_assert(sizeof(R<int>::S3) == 32);
[[gnu::always_inline]] inline int f() { return 1; }
[[__gnu__::__noinline__]] int g() { return 2; }
__attribute__((visibility("hidden"))) int h();
[[gnu::visibility("hidden")]] int h2();
[[gnu::aligned(64)]] int v;
static_assert(alignof(decltype(v)) == 4);
struct P { int f(); };
__attribute__((always_inline)) inline int P::f() { return 3; }
struct M {
  static union alignas(64) Base { long base; char line[64]; } g_base_ __attribute__((require_constant_initialization));
};
M::Base M::g_base_;
static_assert(sizeof(M::Base) == 64);
[[gnu::cold]] void cold1() {}
[[nodiscard, gnu::noinline]] int n1() { return 0; }
void stmt(int x) { [[gnu::unused]] int y = x; switch (x) { case 1: x++; [[gnu::fallthrough]]; default: break; } }
using V [[gnu::vector_size(16)]] = float;
static_assert(sizeof(V) == 16);

struct [[gnu::aligned(8)]] Small { char c; };
struct __attribute__((aligned(64))) Big { int x; };
struct After { int x; } __attribute__((aligned(16)));
static_assert(sizeof(Small) == 8 && sizeof(Big) == 64 && sizeof(After) == 16);
Big bigs[2];
[[gnu::aligned(128)]] char aligned_char;
int main()
{
    if (reinterpret_cast<unsigned long>(&bigs[1]) % 64 ||
        reinterpret_cast<unsigned long>(&aligned_char) % 128 ||
        reinterpret_cast<unsigned long>(&M::g_base_) % 64)
        return 1;
    stmt(1);
    cold1();
    P p;
    if (f() + g() + p.f() + n1() != 6)
        return 2;
    return 0;
}
