/* [temp.deduct.partial]: TT<A> against a template parameter alone is the
   more specialized; [abi:mangling-compression]: a template
   template-parameter in a constraint is a candidate */
struct Loc { };
template <class T> struct Tagged { int v; };
struct HeapObject {};
template <template <class> class Holder, class To, class From>
concept HasCast = requires(Holder<From> v) { v.v; };
template <class T> concept Yes = true;
template <class To, class From, template <class> class Holder>
  requires HasCast<Holder, To, From>
inline Holder<To> Cast(Holder<From> value, Loc loc = Loc{}) { return Holder<To>{value.v}; }
template <class Derived, class Base>
  requires Yes<Base>
inline Derived &Cast(Base &from, Loc loc = Loc{}) { static Derived d; return d; }
int f(Tagged<HeapObject> host) { return Cast<int>(host).v; }
int main() { Tagged<HeapObject> h{3}; return f(h) != 3; }
