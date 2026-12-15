/* [abi:expressions] <requirement> ::= T <type>: a type-requirement of a
   requires-expression in a requires-clause (libstdc++'s _IterMove::operator()),
   an alias template's specialization mangled as the type it names */
namespace std { template <class T> T &&declval(); }
template <class T> concept adl = requires(T t) { t.x; };
template <class T> using ref_t = decltype(*std::declval<T&>());
template <class T> using res = T;
struct IM {
    template <class T> requires adl<T> || requires { typename ref_t<T>; }
    constexpr res<T> operator()(T&& e) const { return e; }
};
// MANGLE: _ZNK2IMclIRPiQoo3adlIT_ErqTDTdeclsr3stdE7declvalIRS3_EEEEEES3_OS3_
void use() { int x = 1; int *p = &x; IM{}(p); }
