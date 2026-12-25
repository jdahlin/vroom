// [abi:mangling-compression], [impl.clang]: the prefix of a dependent name in
// a member template's constraint is another one than in its type.
template <bool> struct identity_if {
    template <class T> using invoke = T;
};
template <class T> concept any = true;
template <class T> struct Holds {
    using type = T;
};

template <class D> struct view {
    template <bool B = true>
        requires any<typename identity_if<B>::template invoke<D>>
    typename Holds<typename identity_if<B>::template invoke<D>>::type size()
    {
        return {};
    }
};

// MANGLE: _ZN4viewIiE4sizeILb1EQ3anyIN11identity_ifIXTL0__EE6invokeIT_EEEEEN5HoldsINS2_IXT_EE6invokeIiEEE4typeEv
int f(view<int> v) { return v.size(); }
