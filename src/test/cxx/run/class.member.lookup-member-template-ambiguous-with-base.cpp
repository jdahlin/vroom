// [class.member.lookup]/6, [temp.deduct]/8: &checker<T>::invalidate, where
// a base declares int invalidate and T a member function template of the
// same name, is ambiguous: a substitution failure that leaves the other
// overload (LLVM's PassManagerInternal.h ResultHasInvalidateMethod).

template <int N> struct rank : rank<N - 1> {};
template <> struct rank<0> {};
struct Yes { char c[2]; };
struct No { char c[1]; };
template <class R> struct has_invalidate {
    template <class T, class U> static No nonce(T U::*);
    struct base { int invalidate; };
    template <class T> struct checker : base, T {};
    template <class T> static decltype(nonce(&checker<T>::invalidate)) check(rank<1>);
    template <class T> static Yes check(rank<0>);
    static constexpr bool value = sizeof(check<R>(rank<1>())) == sizeof(Yes);
};
struct A { template <class X> bool invalidate(X &); };
struct B { int other; };
int main() {
    static_assert(has_invalidate<A>::value, "A");
    static_assert(!has_invalidate<B>::value, "B");
    if (!has_invalidate<A>::value)
        return 1;
    return 0;
}
