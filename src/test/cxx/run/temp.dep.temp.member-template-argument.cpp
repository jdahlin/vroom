/* [temp.dep.temp]/4: a member template of the class template being defined
   is a dependent template argument: each instantiation's own (Boost.MP11's
   mp_lambda, Boost.Hana's metafunctions) */
template <template <class...> class F> struct Bind {
    template <class... U> using fn = F<U...>;
};
template <class T> struct Lambda {
    template <class... U> using make = T;
    template <class... U> struct Box {
        T value;
    };
    using type = Bind<make>;
    using boxes = Bind<Box>;
};
template <class T> using lambda = typename Lambda<T>::type;
template <class T, class U> struct Same {
    static constexpr int value = 0;
};
template <class T> struct Same<T, T> {
    static constexpr int value = 1;
};
static_assert(Same<Lambda<int>::boxes, Bind<Lambda<int>::Box>>::value);

/* [temp.arg]/2: a template-argument X<int>::fn<> is a type-id */
int main()
{
    if (!Same<lambda<int>::fn<>, int>::value ||
        !Same<long, lambda<long>::fn<void>>::value)
        return 1;
    if (Same<lambda<int>::fn<>, long>::value)
        return 2;
    Lambda<short>::boxes::fn<int> box{7};
    return sizeof(box) != sizeof(short) || box.value != 7;
}
