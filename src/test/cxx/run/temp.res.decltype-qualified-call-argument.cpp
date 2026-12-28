/* [temp.res.general]/4, [temp.arg]/2: decltype(e)::size() with a dependent e
   is an expression, no function type.  Boost.PFR's flat_array_of_type_ids */
template <unsigned long N> struct Sequence {
    static const unsigned long size = N;
};
template <unsigned long N> using Make = Sequence<N>;
template <class T> struct Array {
    static constexpr unsigned long size() { return sizeof(T) + 1; }
};
template <class T> constexpr auto ids() { return Array<T>{}; }
template <class T> auto through_alias()
{
    typedef T type;
    return Make<decltype(ids<type>())::size()>();
}
template <class T> auto direct()
{
    return Sequence<decltype(ids<T>())::size() + 1>();
}

int main()
{
    return through_alias<int>().size + direct<char>().size -
           (sizeof(int) + 1 + 3);
}
