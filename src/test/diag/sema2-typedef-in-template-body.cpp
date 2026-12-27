/* diag-vxx-flags: -std=c++20 */
/* [temp.res]/8, [temp.inst]: a typedef in a function template's body is made
   in each instantiation, whether named again or not, and defines what its
   template arguments use (Boost.ConceptCheck's function_requires) */
template <void (*)()> struct Uses {
};
template <class T> struct Requires {
    static void check()
    {
        T::required();
    }
};
struct Given {
    using type = int;
    static void required();
};
struct Lacking {
};

template <class T> void by_typedef()
{
    typedef Uses<&Requires<T>::check> unused;
}
template <class T> void by_member()
{
    typedef typename T::type unused, *pointer;
}
template <class T> void by_alias()
{
    using unused = typename T::type;
}

void test()
{
    by_typedef<Given>();
    by_member<Given>();
    by_alias<Given>();
    by_typedef<Lacking>();
    by_member<Lacking>();
    by_alias<Lacking>();
}
