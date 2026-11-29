/* [over.match.class.deduct]/1.1: an implicit guide has its constructor's
   constraints, so it is more constrained than an unconstrained
   deduction-guide of the same parameters and preferred by [over.match.best]
   (partial ordering, [temp.func.order]) before the deduction-guide rule */
template <class T> concept True = true;
double arr3[3];
template <class T> struct X {
    int size;
    template <class U>
    constexpr X(T, U (&)[3])
        requires True<T>
        : size(sizeof(T))
    {
    }
};
template <class T, class U> X(T, U (&)[3]) -> X<U>;
template <class T> struct Z {
    template <class U>
        requires True<U>
    Z(T, U)
    {
    }
};
template <class T, class U> Z(T, U) -> Z<U>;
template <class T> struct W {
    W(T)
        requires True<T>
    {
    }
};
template <class T> W(T) -> W<long>;
int main()
{
    X x(3, arr3);
    Z z(1, 2.0);
    W w(1);
    if (x.size != 4)
        return 1;
    if (!__is_same(decltype(z), Z<int>) || !__is_same(decltype(w), W<int>))
        return 2;
    return 0;
}
