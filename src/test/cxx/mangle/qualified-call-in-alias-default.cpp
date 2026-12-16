/* [abi:expressions]: a namespace-qualified call in an alias template's default
   argument, named in the signature from where the alias is, not the function
   (libstdc++'s std::visit: decltype(__variant::__as(...))). */
namespace s { namespace d { namespace v {
template <class T> T &&as(T &&x) { return static_cast<T &&>(x); }
template <class T, class R = decltype(v::as(T()))>
using Get = R;
template <class T> using Res = Get<T>;
} }
template <class T> constexpr d::v::Res<T> visit(T &&t) { return static_cast<T &&>(t); }
}
namespace s { namespace d { namespace v {
template <class T, class R = decltype(v::as(T()))>
using Get2 = R;
} } }
void use() { s::visit(1); }
int main() { use(); return 0; }
// MANGLE: _ZN1s5visitIiEEDTclsr1vE2ascvT__EEEOS1_
