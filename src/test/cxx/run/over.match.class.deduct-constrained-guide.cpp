/* [temp.deduct.guide], [temp.constr.decl]/2: a deduction guide whose
   template-head has a requires-clause is a candidate when its constraints
   are satisfied. */
template <class T> concept Int = __is_same(T, int);

template <class A, class B> struct W {
    A a;
    B b;
    int pick = 0;
};
template <class A, class B>
    requires(Int<A> && Int<B>)
W(A, B) -> W<A, B>;
template <class A, class B>
    requires(!Int<A>)
W(A, B) -> W<B, B>;

int main()
{
    W v(1, 2);
    W w('a', 5);
    static_assert(__is_same(decltype(v), W<int, int>));
    static_assert(__is_same(decltype(w), W<int, int>));
    return v.a + v.b * 10 + w.a + w.b * 100 != 1 + 20 + 'a' + 500;
}
