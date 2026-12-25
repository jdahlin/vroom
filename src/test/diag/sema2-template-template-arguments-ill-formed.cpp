/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.arg.template]/4, [temp.arg.nontype]: arguments of types that depend,
   compared; [expr.prim.lambda.capture]/17: where an init-capture's ellipsis
   is */
template <int> struct Value;
template <class> struct Taken;
template <template <class> class> struct Templated;
template <class, class...> struct More;
template <class, class> struct Two;
template <template <int, int> class> struct OfTwoValues;
template <template <class> class> struct OfType;
template <template <int> class> struct OfValue;
template <template <template <class> class> class> struct OfTemplate;
using One = OfTwoValues<Value>;
using Other = OfType<Value>;
using Type = OfValue<Taken>;
using Nested = OfType<Templated>;
using Pack = OfType<More>;
using Extra = OfType<Two>;
using Deep = OfTemplate<Taken>;
using Good = OfTemplate<Templated>;
template <template <class> class X> int function();
int called = function<Value>();

template <class T, class U> struct Around {
    template <template <T *> class> struct Of;
};
template <int *> struct Pointer;
template <long *> struct Long;
Around<int, long>::Of<Pointer> *same;
Around<int, long>::Of<Long> *different;

template <int *> struct P {};
template <int &> struct R {};
template <int N, int *Q, bool B> struct Within {
    Value<Q> pointer;
    P<N> value;
    P<Q> good;
    R<N> reference;
    Value<B> promoted;
};

template <class... T> int captures(T... t)
{
    return [t = t...] { return 0; }() + [... u = t] { return 0; }();
}
