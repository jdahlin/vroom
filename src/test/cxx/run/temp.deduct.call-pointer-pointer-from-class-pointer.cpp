/* [temp.deduct.call]: D** never matches the address of a class object: that
   candidate drops out */
template <class T> struct Tagged { int v; };
struct A {}; struct B {};
template <class To, class From, template <class> class H>
bool TryCast(H<From> value, H<To> *out) { out->v = value.v; return true; }
template <class D, class Base> bool TryCast(Base &value, D **out) { return false; }
template <class D, class Base> bool TryCast(Base *value, D **out) { return false; }
int main() { Tagged<A> a{3}; Tagged<B> b{0}; return !TryCast(a, &b) || b.v != 3; }
