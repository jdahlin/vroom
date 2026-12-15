/* [impl.clang] the requires-clause of a member function template of a class
   specialization names the class's own variable template (libstdc++'s
   allocator_traits<A>::construct with __can_construct<_Alloc, _Tp, _Args...>):
   Q <variable template-id> with the class's parameter T_, the template's own
   TL0__ and its pack DpTL0_0_. */
struct TraitsBase {
    template <class A2, class T, class... Args>
    static constexpr bool can = true;
};
template <class A> struct Traits : TraitsBase {
    template <class T, class... Args> requires can<A, T, Args...>
    static void construct(A &, T *, Args &&...) {}
};
struct Alloc {};
void f(Alloc &a, int *p) { Traits<Alloc>::construct(a, p, 1); }
// MANGLE: _ZN6TraitsI5AllocE9constructIiJiEQ3canIT_TL0__DpTL0_0_EEEvRS0_PS3_DpOT0_
