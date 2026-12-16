/* diag-flags: -x c++ -std=c++20 */
// [basic.def.odr]: the second definition is the error; the first one's class
// stays the class others derive from.
struct R { virtual ~R(); int r; };
struct B : virtual R { int b; };
struct D : virtual B { int d; };
struct R { int x; };
struct B { int x; };
struct E : D { int e; };
struct F : virtual B, virtual R {};
E e;
F f;
B *b = &e;
R *r = &f;
D *d = (D *)b;
D *dd = dynamic_cast<D *>(b);
void g() {
  e.r = 1;
  e.x = 2;
}
static_assert(sizeof(F) == 40); // B and R laid out as first defined
