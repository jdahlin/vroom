/* [abi:expressions]: a requires-clause naming a member alias of a partial
   specialization's class is mangled as the aliased type in the partial
   specialization's parameters, in a member and a member template of it
   (V8's Tagged<Union<Ts...>>) */
template <class A, class B> inline constexpr bool same = __is_same(A, B);
template <class A, class B> inline constexpr bool any = true;
template <class... T> struct Union {};
struct Smi {};
struct HeapObject {};
using MaybeObject = Union<Smi, HeapObject>;

template <class T> struct Tagged;
template <class... Ts> struct Tagged<Union<Ts...>> {
    using This = Union<Ts...>;
    explicit Tagged(unsigned long) requires same<This, MaybeObject> {}
    template <class U> Tagged(U *) requires(any<U, This>) {}
    void h() requires any<This, Smi> {}
};

/* (a primary template's parameter of the alias's name) */
template <class This> struct Named;
template <class Q> struct Named<Q *> {
    using This = Union<Q>;
    template <class U> void g(U) requires any<U, This> {}
    void h() requires any<This, Smi> {}
};

int main()
{
    Smi s;
    Tagged<MaybeObject> t(1ul);
    Tagged<MaybeObject> u(&s);
    t.h();
    u.h();
    Named<int *> n;
    n.g(1);
    n.h();
    return 0;
}
