/* [abi:expressions] c ? a : b in a requires-clause is qu <expression> <expression>
   <expression> (libstdc++ ranges::__copy_or_move) */
template <bool B, class A, class C> struct Cond { using type = A; };
template <class A, class C> struct Cond<false, A, C> { using type = C; };
template <bool B, class A, class C> using cond_t = typename Cond<B, A, C>::type;
template <class I, class O> concept movable = true;
template <class I, class O> concept copyable = true;
template <class I, class O> struct mres { I in; O out; };
template <class I, class O> struct cres { I in; O out; };
template <bool IsMove, class I, class O> requires (IsMove ? movable<I, O> : copyable<I, O>)
constexpr cond_t<IsMove, mres<I, O>, cres<I, O>> f(I i, O o) { return {i, o}; }
// MANGLE: _Z1fILb0EPiS0_QquT_7movableIT0_T1_E8copyableIS1_S2_EEN4CondIXT_E4mresIS1_S2_E4cresIS1_S2_EE4typeES1_S2_
void use() { int *p = 0; f<false>(p, p); }
