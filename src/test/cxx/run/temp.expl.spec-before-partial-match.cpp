/* [temp.expl.spec]/1: M<X> names its explicit specialization; the partial
   specialization, whose argument needs __is_base_of(H, X) of the incomplete
   X, is not matched (V8's MachineTypeOf<ExternalReference> in tnode.cc) */
template <bool B> struct ei {};
template <> struct ei<true> { using type = void; };
template <bool B> using en = typename ei<B>::type;
struct H {};
class X;
template <class T, class E = void> struct M { static constexpr int value = 0; };
template <class T> struct M<T, en<__is_base_of(H, T)>> { static constexpr int value = 1; };
template <> struct M<X> { static constexpr int value = 2; };
int main() { return M<X>::value - 2; }
