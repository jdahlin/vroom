/* [abi:mangle.function-type], [abi:expressions]: a requires-clause whose
   template argument is a pack of references or pointers, Ts &...: the ...
   is the next element of the template-argument-list, Dp <type> */
template <class... Es> constexpr bool cons() { return true; }
template <class... Ts> requires (cons<Ts &...>()) void f(Ts...) {}
template <class... Ts> requires (cons<const Ts *...>()) void g(Ts...) {}
void use() { f(1); g(1); }
// MANGLE: _Z1fIJiEQcl4consIDpRT_EEEvDpS0_
// MANGLE: _Z1gIJiEQcl4consIDpPKT_EEEvDpS0_
