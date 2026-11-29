/* [abi:expressions] T::A::name in a non-type template parameter's type:
   srN <unresolved-type> <unresolved-qualifier-level>+ E <name>. */
template <bool B, typename T = void> struct enable_if {};
template <typename T> struct enable_if<true, T> { using type = T; };
template <bool B, typename T = void> using enable_if_t = typename enable_if<B, T>::type;
struct yes { static constexpr bool value = true; };
struct P { using IsStrong = yes; int v; };
struct R {
    template <typename A, enable_if_t<A::IsStrong::value> * = nullptr> int Trace(const A &p) { return p.v; }
};
int main() { R r; P p{3}; return !(r.Trace(p) == 3); }
