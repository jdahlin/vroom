namespace std {
template <class T, T... I> struct integer_sequence {};
template <unsigned long N> using make_index_sequence = __make_integer_seq<integer_sequence, unsigned long, N>;
template <class T> struct tuple_size;
template <class... T> struct tuple {};
template <class... T> struct tuple_size<tuple<T...>> { static constexpr unsigned long value = sizeof...(T); };
template <class T> inline constexpr unsigned long tuple_size_v = tuple_size<T>::value;
template <class T> struct rr { using type = T; }; template <class T> struct rr<T&> { using type = T; };
template <class T> using remove_reference_t = typename rr<T>::type;
}
template <class F, class Tp, unsigned long... I> int impl(F, Tp, std::integer_sequence<unsigned long, I...>) { return 1; }
template <class F, class Tp>
auto Apply(F &&f, Tp &&a) -> decltype(impl(f, a, std::make_index_sequence<std::tuple_size_v<std::remove_reference_t<Tp>>>())) { return 1; }
int main() { std::tuple<int, int> t; return Apply(1, t) - 1; }
