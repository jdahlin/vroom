/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* [class.union.anon], [class.union], [class.base.init]/13: ill-formed
   anonymous unions and structs, clang's messages and places */
struct S { S(); S(const S &); ~S(); int s; }; struct NT { NT(); };
struct A1 { static union { int a; }; };
struct A2 { mutable union { int a; }; };
struct A3 { const union { int a; }; volatile struct { int b; }; };
struct A4 { typedef union { int a; }; };
struct A5 { inline union { int a; }; };
struct A6 { constexpr union { int a; }; };
struct A7 { extern union { int a; }; };
struct A8 { virtual union { int a; }; };
struct A9 { static struct { int a; }; };
struct B1 { union { static int a; }; };
struct B2 { union { void f(); int a; }; };
struct B3 { union { struct N { int x; }; int a; }; };
struct B4 { union { struct { int x; } n; int a; }; };
struct B5 { union { typedef int T; int a; }; };
struct B6 { union { enum E { e0 }; int a; }; };
struct B7 { union { int a; private: int b; }; };
struct B8 { struct { int a; protected: int b; }; };
struct B9 { union { private: int a : 3; int : 3; }; };
struct C1 { int a; union { int a; }; };
struct C2 { union { int a; }; int a; };
struct C3 { union { int a; }; union { int a; }; };
struct C4 { union { int a; }; void a(); };
struct C5 { union { int C5; }; };
struct C6 { struct { ~C6(); int q; }; };
struct C7 { union { using X = int; int a; }; };
struct C8 { union { static_assert(true); int a; }; };
struct C9 { struct T { }; union { int T; }; };
struct D1 { union { }; };
struct D2 { struct { }; };
struct D3 { union { union { int a; }; struct { int b, c; }; }; int d() { return a + b + c; } };
struct D4 { class { int z; }; };
struct D5 { class { public: int z; }; int f() { return z; } };
struct D6 { struct : S { int a; }; };
struct D7 { struct { virtual void f(); int a; }; };
struct D8 { union { template <class T> void f(); int a; }; };
struct D9 { union { int &r; int a; }; };
union { int g1; };
static union { int g2; };
struct { int g3; };
static struct { int g4; };
namespace { union { int g5; }; }
static union { S g6; };
static const union { int g7; };
extern union { int g8; };
namespace N { static union { int n1; }; int n1; }
int h1; static union { int h1; };
void f1() { union { int a; const char *p; }; a = 1; p = "J"; }
void f2() { static union { int a; }; a = 1; } /* SR4: 'a' propagates the refusal */
void f3() { struct { int a; }; }
void f4() { union { int a; private: int b; }; }
void f5() { int a; union { int a; }; }
void f6() { union { int a; }; { union { int a; }; a = 1; } int a; }
void f7() { union { S s; }; }
void f8() { extern union { int a; }; }
void f9() { union { int a = 3; }; union { NT n; }; }
struct E1 { union { int a = 1; int b = 2; }; };
union E2 { int x = 0; union { int k; }; union { int z; int y = 1; }; };
union E3 { int x = 0; struct { int a = 1, b = 2; }; };
union E4 { struct { int a = 1, b = 2; }; int x; };
struct E5 { struct { int a = 1, b = 2; }; int x; };
struct E6 { union { int a, b; }; E6() : a(1), b(2) { } };
struct E7 { union { int a; struct { int b, c; }; }; E7() : b(1), c(2) { } E7(int) : a(1), c(2) { } };
struct E8 { union { int a; }; E8() : a(1), a(2) { } };
struct E9 { struct { int &r; const int c; }; E9() { } };
struct F1 { union { const int c; const int d; }; }; F1 f1_;
struct F2 { struct { const int c; }; }; F2 f2_;
struct F3 { union { S s; int i; }; }; F3 f3_;
struct F4 { union { S s; int i; }; F4() { } ~F4() { } }; F4 f4_; F4 f4c(f4_);
struct F5 { union { S s; int i; }; ~F5() { } }; F5 f5_;
struct F6 { union { S s; int i = 1; }; F6() { } }; F6 f6_;
struct F7 { union { S s; int i = 1; }; ~F7() { } }; F7 f7_; F7 f7c(f7_); void f7a(F7 &a, F7 &b) { a = b; }
