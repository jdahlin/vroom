/* [abi:expressions] a requires-clause calling a static member function over a pack in a fold, and variable templates (V8's Module::TransitionStatus) */
enum St { a, b };
template <class T, class U> constexpr bool same = __is_same(T, U);
template <class T> struct Holder {}; template <class T> struct H2 {};
template <class M, St... s> struct In {};
struct Mod {
  static constexpr bool Valid(St f, St t) { return f != t; }
  template <St kTo, template <class> class H, class M, St... kStates>
  requires((Valid(kStates, kTo) && ...) && (same<H<M>, Holder<M>> || same<H<M>, H2<M>>))
  static H<In<M, kTo>> T(H<In<M, kStates...>> m) { return {}; }
};
auto g(Holder<In<int, a>> h) { return Mod::T<b>(h); }
// MANGLE: _ZN3Mod1TIL2St1E6HolderiJLS1_0EEQaafraaclL_ZNS_5ValidES1_S1_ET2_T_Eoo4sameIT0_IT1_ES2_IS4_EE4sameIS5_2H2IS4_EEEES3_I2InIS4_JXT_EEEES3_IS9_IS4_JXspT2_EEEE
