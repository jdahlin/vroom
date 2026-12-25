/* [impl.clang] in a requires-clause a parameter of a class template between
   the outermost one and the member's own template has its level, TL0__, and so
   has a pointer to it; one of the outermost stays T_ */
template <class A, class B> constexpr bool conv = true;
template <class T> struct Outer {
    template <class U> struct Inner {
        // MANGLE: _ZN5OuterIiE5InnerIlE11no_templateEPiPlQaa4convIPT_PTL0__E4convIS7_S5_E
        int no_template(T *, U *) requires(conv<T *, U *> && conv<U, T>) { return 0; }
        // MANGLE: _ZN5OuterIiE5InnerIlE12own_templateIcEEiPiPlPT_Qaa4convIS7_PTL0__E4convIS9_PTL1__E
        template <class X> int own_template(T *, U *, X *) requires(conv<T *, U *> && conv<U *, X *>) { return 0; }
        // MANGLE: _ZN5OuterIiE5InnerIlE8by_valueIcLi3EEEiPT_Qaaaa4convITL0__TL1__E4convIS4_S7_E4convIPS6_PS7_E
        template <class X, int J> int by_value(X *) requires(conv<U, X> && conv<T, X> && conv<U *, X *>) { return 0; }
    };
};
int use(Outer<int>::Inner<long> &n, int *i, long *l, char *c)
{
    return n.no_template(i, l) + n.own_template(i, l, c) + n.by_value<char, 3>(c);
}
