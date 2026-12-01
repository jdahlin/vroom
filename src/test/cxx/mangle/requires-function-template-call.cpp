/* [abi:expressions] a call of a function template in a requires-clause:
   cl <source-name> <template-args> <expression>* E, over a pack in a fold
   (V8's Module::TransitionStatus) */
enum class St { a, b };
template <St... s>
struct In {};
template <St to>
constexpr bool valid(St s)
{
    return s != to;
}
template <St kTo, St... kStates>
    requires((valid<kTo>(kStates) && ...))
In<kTo> T(In<kStates...> m)
{
    return {};
}
auto use(In<St::a> h)
{
    return T<St::b, St::a>(h);
}
// MANGLE: _Z1TIL2St1EJLS0_0EEQfraacl5validIXT_EET0_EE2InIJXT_EEES1_IJXspT0_EEE
