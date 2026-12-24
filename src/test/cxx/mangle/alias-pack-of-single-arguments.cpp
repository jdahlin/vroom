/* [impl.clang] a pack an alias template binds to single arguments is expanded
   in the alias's expression, one operand each and no sp (mpark's
   dispatch_result_t<Visitor, V> in visit_alt's requires-clause) */
template <class T> T &&declval();
template <class... A> int f(A &&...);
template <class... V> using result = decltype(f(declval<V>()...));
template <class R> inline constexpr bool can = true;

// MANGLE: _Z3oneIiQ3canIDTcl1fcl7declvalIT_EEEEEEiOS0_
template <class A> requires can<result<A>> int one(A &&) { return 1; }
// MANGLE: _Z3twoIicQ3canIDTcl1fcl7declvalIT_EEcl7declvalIT0_EEEEEEiOS0_OS1_
template <class A, class B> requires can<result<A, B>> int two(A &&, B &&) { return 2; }
// MANGLE: _Z8returnedIiEDTcl1fcl7declvalIT_EEEEOS0_
template <class A> result<A> returned(A &&) { return 3; }
// MANGLE: _Z8compoundIiEDTcl1fcl7declvalIPT_EEcl7declvalIRKS0_EEcl7declvalIS1_EEEEOS0_
template <class A> result<A *, const A &, A *> compound(A &&) { return 4; }
// MANGLE: _Z3ownIJicEEDTcl1fspcl7declvalIT_EEEEDpOS0_
template <class... A> result<A...> own(A &&...) { return 5; }

int use() { return one(1) + two(1, 'c') + returned(1) + compound(1) + own(1, 'c'); }
