/* [temp.arg.template]/4 (P0522): R<T> in a partial specialization deduces R
   as a template with more parameters when A's arguments for them are the
   defaults (V8's next_contains_reducer over ReducerStack); other
   arguments do not match */
template <bool B> struct bc { static constexpr bool value = B; };
template <template <typename> typename A, template <typename> typename B> struct eq1 : bc<false> {};
template <template <typename> typename A> struct eq1<A, A> : bc<true> {};
template <typename N, template <typename> typename Red> struct ncr : bc<false> {};
template <template <typename> typename R, typename T, template <typename> typename Red>
struct ncr<R<T>, Red> { static constexpr bool value = eq1<R, Red>::value || ncr<T, Red>::value; };
template <typename N> struct A1 {};
template <typename N> struct A2 {};
template <typename N> struct A3 {};
struct Bot {};
template <class, class = int> struct Two {};
template <class... X> struct Var {};
static_assert(ncr<A1<A2<Bot>>, A2>::value);
static_assert(!ncr<A1<A2<Bot>>, A3>::value);
static_assert(ncr<Two<A2<Bot>>, A2>::value);
static_assert(!ncr<Var<A2<Bot>, int>, A2>::value);
static_assert(ncr<A1<Var<A2<Bot>>>, A1>::value);
template <class N> struct M2 { static constexpr int v = 0; };
template <template <class> class R, class T> struct M2<R<T>> { static constexpr int v = 1; };
static_assert(M2<Two<char>>::v == 1);
static_assert(M2<Two<char, double>>::v == 0);
int main() { return 0; }
