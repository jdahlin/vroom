/* [temp.dep.expr]/3: a variable template-id is dependent while one of its
   arguments is, also where only its qualifier's are known: in a member template
   of an instantiated class (Boost.Outcome's converting constructors) */
template <bool B> struct Enable {
};
template <> struct Enable<true> {
    using type = int;
};
template <class T> struct Is_int {
    static constexpr bool value = false;
};
template <> struct Is_int<int> {
    static constexpr bool value = true;
};

template <class A> struct Predicates {
    template <class T> static constexpr bool both = Is_int<T>::value;
    template <class T, class U = A>
    static constexpr bool defaulted = Is_int<U>::value && !both<T>;
    template <class... T>
    static constexpr int count = static_cast<int>(sizeof...(T));
};

template <class A> struct Outcome {
    int which;
    template <class T,
              typename = typename Enable<Predicates<A>::template both<T>>::type>
    constexpr Outcome(const T *) : which(1)
    {
    }
    template <class T, typename = typename Enable<
                           Predicates<A>::template defaulted<T>>::type>
    constexpr Outcome(T *) : which(2)
    {
    }
    template <class T>
    Enable<Predicates<A>::template defaulted<T>>::type f(T *)
    {
        return 3;
    }
    template <class T, class U>
    static int g(int (*)[Predicates<A>::template count<T, U, A>])
    {
        return Predicates<A>::template count<T, U>;
    }
};

int main()
{
    const int i = 0;
    char c = 0;
    int three[3];
    if (Outcome<int>(&i).which != 1 || Outcome<int>(&c).which != 2)
        return 1;
    Outcome<int> o(&c);
    if (o.f(&c) != 3)
        return 2;
    if (Outcome<int>::g<char, long>(&three) != 2)
        return 3;
    return 0;
}
