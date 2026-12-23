/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.spec.partial.member]: the constraint of a partial specialization of
   a member class template names the enclosing class template's parameters,
   which each specialization of it answers for itself */
template <class T> concept Big = sizeof(T) > 1;

template <bool C, class T> struct Maybe {
    using type = const T;
};
template <class T> struct Maybe<false, T> {
    using type = T;
};

template <class V> struct View {
    template <bool Const> using Base = typename Maybe<Const, V>::type;
    template <bool Const> struct Category {
        static int get()
        {
            return 1;
        }
    };
    template <bool Const>
        requires Big<Base<Const>>
    struct Category<Const> {
        static int get()
        {
            return 2;
        }
    };
};

int main()
{
    int wide = View<long long>::Category<false>::get();
    int narrow = View<char>::Category<false>::get();
    int const_wide = View<long long>::Category<true>::get();
    return wide * 100 + narrow * 10 + const_wide - 212;
}
