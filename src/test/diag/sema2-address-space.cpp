/* diag-vxx-flags: -ferror-limit=0 -std=c++20 */
/* [ext:clang_address_space] address_space(N): no other space is converted
   to but by a C-style cast, and what may not have one */
#define A(n) __attribute__((address_space(n)))
struct B { int v; int f(); };
struct D : B {};
A(1) D obj{};
A(1) int number;
int A(1) *p1 = &number;
int A(2) *p2 = p1;
void *none = p1;
void A(1) *any = p1;
void parameter(A(1) int p, A(1) int *fine);
struct M { A(1) int field; A(1) int *pointer; A(1) static int shared; };
int &r = number;
const int &rc = number;
void casts() {
  int *a = (int *)p1;
  int *b = reinterpret_cast<int *>(p1);
  int *c = static_cast<int *>(p1);
  int *d = const_cast<int *>(p1);
}
void uses(int *q) {
  A(1) int automatic;
  A(1) static int kept;
  A(1) int *fine;
  obj.f();
  p1 == q;
  1 ? p1 : p2;
}
A(1) A(2) int two;
typedef A(1) int One;
A(2) One again;
A(-1) int negative;
A(99999999) int large;
A("x") int text;
A() int empty;
void to_reference(int &);
void to_pointer(int *);
struct S { void f(); void f() const; };
A(1) S s{};
void notes() {
  to_reference(number);
  to_pointer(p1);
  s.f();
  B copy = obj;
}
