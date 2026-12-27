/* [namespace.udecl]/3: the nested-name-specifier of a member
   using-declaration ends with a member template's template-id of a template
   parameter; its arguments are no conversion function's type (Boost.HOF's
   reveal) */
struct Last {
    template <class F> struct Overloads {
        int operator()(F)
        {
            return 1;
        }
        int named(F)
        {
            return 10;
        }
        using type = F;
        operator F()
        {
            return F(7);
        }
    };
};
template <class F, class A> struct Pointed {
    int operator()(F *)
    {
        return 2;
    }
};
template <class A> struct Failures {
    template <class F, class Base = Last>
    struct Overloads : Pointed<F, A>, Base::template Overloads<F> {
        using Pointed<F, A>::operator();
        using Base::template Overloads<F>::operator();
        using Base::template Overloads<F>::named;
        using typename Base::template Overloads<F>::type;
        using Base::template Overloads<F>::operator F;
    };
};

int main()
{
    Failures<char>::Overloads<int> one;
    int i = 0;
    if (one(3) != 1 || one(&i) != 2 || one.named(3) != 10)
        return 1;
    Failures<char>::Overloads<int, Failures<int>> two;
    Failures<char>::Overloads<int>::type seven = one;
    if (two(3) != 1 || seven != 7)
        return 2;
    return 0;
}
