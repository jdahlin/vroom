// Boost scope/detail/compact_storage.hpp: T(static_cast<Args&&>(args)...) of a
// base T with one argument in the pack (an empty base, a plain aggregate).
struct D { void operator()(int*) const {} };
struct E { int v; };
template<class T> struct cs : private T {
  template<class... A> constexpr cs(A&&... a) : T(static_cast<A&&>(a)...) {}
  T& get() { return *static_cast<T*>(this); }
};
int main() { cs<D> a(D{}); cs<E> b(E{4}); cs<E> c; return b.get().v == 4 ? 0 : 1; }
