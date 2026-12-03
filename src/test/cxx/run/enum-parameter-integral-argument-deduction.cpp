/* [temp.arg.nontype]/2, [conv.prom]/4, [temp.deduct]/2: a parameter of an
   unscoped enumeration type as the argument of an integral parameter, the
   enumerator given explicitly and the rest deduced from a base (LLVM's
   PointerSumType: LookupOverload<N>) */
typedef unsigned long uptr;
template <uptr N, typename P> struct M { static constexpr uptr Tag = N; using PointerT = P; };
template <typename TagT, typename... Ms> struct H : Ms... {
  template <TagT N, typename P> static M<N, P> LO(M<N, P> *);
  template <TagT N> static void LO(...);
  template <TagT N> struct Lookup { using MemberT = decltype(LO<N>(static_cast<H *>(nullptr))); using PointerT = typename MemberT::PointerT; };
};
enum K { A, B };
struct S { H<K, M<A, int *>, M<B, char *>>::Lookup<B>::PointerT p; };
int main() { char c; S s; s.p = &c; return 0; }
