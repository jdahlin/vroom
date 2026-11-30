// [temp.class.spec]/8.2 restricts the partial specialization's own
// arguments; a template-id nested in them, whose parameter type depends on
// the specialization's parameter (libc++'s __bit_iterator<_Cp, false> in
// __bit_reference), is not one of them.
struct V { using storage = unsigned; };
template <class C, bool B, typename C::storage = 0> struct it { static const int v = 0; };
template <class Alg, class... R> struct spec { static const int v = 1; };
template <class C> struct spec<int, it<C, false> > { static const int v = 2; };
static_assert(spec<int, it<V, false>>::v == 2);
static_assert(spec<long, it<V, false>>::v == 1);
int main() { return spec<int, it<V, false>>::v - 2; }
