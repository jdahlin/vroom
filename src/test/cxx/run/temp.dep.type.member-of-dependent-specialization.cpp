/* [temp.dep.type]/9, [temp.names]/3: a member named through a specialization
   depends on what its qualifier depends on, and through the current
   instantiation it is what the class declares */
template <class A, class B> struct Same {
    static const bool value = false;
};
template <class A> struct Same<A, A> {
    static const bool value = true;
};
template <class C> struct Text {
    typedef C char_type;
};
template <class C> struct Base {
    typedef Text<C> string_type;
};
template <> struct Base<long> {
    typedef Text<short> string_type;
};

/* Base<T>::string_type depends, Base<int>::string_type does not */
template <class T> struct Derived : Base<T> {
    typedef typename Base<T>::string_type own;
    typedef typename Base<T>::string_type::char_type own_char;
    typedef Base<int>::string_type::char_type known;
    using typename Base<T>::string_type;
};

/* a member template of the current class, whose type depends on T */
template <class T> struct Current {
    template <class U> struct Member {
        typedef Text<T> type;
        typedef Text<U> other;
    };
    template <int N> struct Sized {
        static const int value = N + sizeof(T);
    };
    static const int number = 2;
    typedef typename Current<T>::template Member<int>::type::char_type written;
    typedef typename Current<T>::Member<int>::type::char_type through_self;
    typedef typename Member<int>::type::char_type unqualified;
    typedef typename Member<int>::other::char_type other;
    /* no `template` is needed */
    typedef Text<Current<T>::Sized<3>> sized;
    static const int three = Text<Current<T>::Sized<3>>::char_type::value;
    /* and here the < is the operator */
    static const bool less = Same<Text<Same<int, int>>,
                                  Text<Same<int, int>>>::value &&
                             Current<T>::number < 3;
    template <bool, class A> struct Only {
        typedef A type;
    };
    typedef typename Only<Current<T>::number < 3, T>::type chosen;
};

int main()
{
    if (!Same<Derived<char>::own_char, char>::value ||
        !Same<Derived<long>::own_char, short>::value ||
        !Same<Derived<long>::own, Derived<long>::string_type>::value ||
        !Same<Derived<char>::known, int>::value)
        return 1;
    if (!Same<Current<char>::written, char>::value ||
        !Same<Current<char>::through_self, char>::value ||
        !Same<Current<char>::unqualified, char>::value ||
        !Same<Current<char>::other, int>::value)
        return 2;
    if (Current<char>::three != 4 || !Current<char>::less)
        return 3;
    if (!Same<Current<char>::chosen, char>::value)
        return 4;
    return 0;
}
