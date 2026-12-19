/* [abi:mangling-type], [temp.dep.type]/9: typename Q::template X<A>::name,
   the qualifier a member template's specialization of a dependent type
   (Boost.Cobalt's use_op_t::as_default_on): the qualifier's prefix, X, its
   arguments, then name */
namespace std {
template <class T> struct decay {
    using type = T;
};
template <class T> struct decay<T &> {
    using type = T;
};
template <class T> using decay_t = typename decay<T>::type;
} // namespace std

template <class E> struct wrap : E {};

template <class T>
typename std::decay_t<T>::template rebind<int>::other plain(T &&);

struct S {
    template <class T>
    static typename std::decay_t<T>::template rebind<
        wrap<typename std::decay_t<T>::executor_type>>::other
    as_default_on(T &&);
};

struct X {
    struct executor_type {};
    template <class E> struct rebind {
        using other = X;
    };
};

void use(X &x)
{
    // MANGLE: _Z5plainIR1XENSt5decayIT_E4type6rebindIiE5otherEOS3_
    plain(x);
    // MANGLE: _ZN1S13as_default_onIR1XEENSt5decayIT_E4type6rebindI4wrapINS6_13executor_typeEEE5otherEOS4_
    S::as_default_on(x);
}
