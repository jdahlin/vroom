/* [abi:expressions] a fold over the function template's own pack in its
   return type (LLVM's ExecutionSession::registerCallControllerHandlers):
   <expression> ::= fr <operator-name> <expression>, the pack named T_ */
namespace std {
template <bool B, typename T = void> struct enable_if {};
template <typename T> struct enable_if<true, T> {
    using type = T;
};
template <bool B, typename T = void>
using enable_if_t = typename enable_if<B, T>::type;
template <typename A, typename B> inline constexpr bool is_same_v = false;
template <typename A> inline constexpr bool is_same_v<A, A> = true;
} // namespace std
struct Binding {};
struct Session {
    template <typename... Ts>
    std::enable_if_t<(std::is_same_v<Ts, Binding> && ...), int>
    registerAll(int jd, Ts &&...hs)
    {
        return jd + sizeof...(hs);
    }
    template <typename... Ts>
    std::enable_if_t<(... && std::is_same_v<Ts, Binding>), int>
    registerLeft(int jd, Ts &&...hs)
    {
        return jd + sizeof...(hs);
    }
};
int use(Session &s)
{
    return s.registerAll(1, Binding(), Binding()) +
           s.registerLeft(1, Binding(), Binding());
}
// MANGLE: _ZN7Session11registerAllIJ7BindingS1_EEENSt9enable_ifIXfraasr3stdE9is_same_vIT_S1_EEiE4typeEiDpOS3_
// MANGLE: _ZN7Session12registerLeftIJ7BindingS1_EEENSt9enable_ifIXflaasr3stdE9is_same_vIT_S1_EEiE4typeEiDpOS3_
