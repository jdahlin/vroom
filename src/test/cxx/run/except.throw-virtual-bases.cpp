/* cxx-run-flags: -fexceptions */
// [except.handle]/3: a handler of a base class (virtual too) takes the object, adjusted to
// that subobject; the thrown object's type is the most derived one.
struct V { int v; V() : v(11) {} virtual ~V() {} };
struct A : virtual V { int a; A() : a(1) {} };
struct B : virtual V { int b; B() : b(2) {} };
struct D : A, B { int d; D() : d(3) {} };
struct Plain { int p; Plain() : p(5) {} };
struct E : Plain, virtual V { int e; E() : e(9) {} };
int main() {
  int seen = 0;
  try { throw D(); } catch (const V &x) { seen += x.v; }
  try { throw D(); } catch (const A &x) { seen += x.a * 100; }
  try { throw D(); } catch (const B &x) { seen += x.b * 1000; }
  try { throw D(); } catch (D x) { seen += x.d * 10000 + x.v; }
  if (seen != 11 + 100 + 2000 + 30011)
    return 1;
  try { throw E(); } catch (const Plain &x) { if (x.p != 5) return 2; }
  try { throw E(); } catch (const V &x) { if (x.v != 11) return 3; }
  return 0;
}
