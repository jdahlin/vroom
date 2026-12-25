/* [temp.dep.type]/5, [temp.alias]/2: decltype of a call of a member template, written in a member alias
   template of a class template, is of the specialization's member also when the alias is named with
   another template's parameter, whose argument comes a substitution later (range-v3's to_vector) */
template <class T> struct Box {
    T value;
};
template <class X> struct Makes {
    template <class T> static Box<T> make(T *);
    template <class T> static Box<X> explicit_(long);
    template <class T> using made = decltype(make(static_cast<T *>(nullptr)));
    template <class T> using asked = decltype(explicit_<T>(0));
};
template <class U> typename Makes<char>::template made<U> one(U u)
{
    return {u};
}
template <class U> typename Makes<short>::template asked<U> two(U u)
{
    return {static_cast<short>(u + 1)};
}
template <class M> struct Calls {
    template <class U> typename M::template made<U> operator()(U u)
    {
        return {u};
    }
};
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;
int main()
{
    static_assert(same<decltype(one(1)), Box<int>>);
    static_assert(same<decltype(two(1)), Box<short>>);
    static_assert(same<decltype(Calls<Makes<char>>()(2L)), Box<long>>);
    return one(1).value + two(1).value + static_cast<int>(Calls<Makes<char>>()(2L).value) - 5;
}
