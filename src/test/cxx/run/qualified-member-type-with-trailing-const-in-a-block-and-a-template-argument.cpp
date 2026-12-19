/* cxx-run-flags: -std=c++20 */
// [dcl.type.simple]: N::S<T>::iterator::value_type const names a type, as a
// block declaration's decl-specifier and as a template-argument (boost
// indirect_iterator_test: iterator_set::iterator::value_type const).
template <class V> struct It
{
    typedef V value_type;
};
template <class T> struct Rep
{
    typedef It<T> const_iterator;
};
template <class T> struct Set
{
    typedef Rep<T> rep_type;
    typedef typename rep_type::const_iterator iterator;
};
template <class I, class V> struct Pair
{
    int size() const
    {
        return static_cast<int>(sizeof(V));
    }
};
typedef Set<long> LongSet;
int main()
{
    LongSet::iterator::value_type const x = 7;
    typedef Pair<LongSet::iterator, LongSet::iterator::value_type const> P;
    P p;
    if (x == 7 && p.size() == static_cast<int>(sizeof(long)))
        return 0;
    return 1;
}
