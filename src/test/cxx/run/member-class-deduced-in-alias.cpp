/* [dcl.spec.auto]/12, [temp.inst]/4: a member class of a class template,
   whose alias names a member function with a deduced return type, defined in
   the class (libstdc++'s filter_view::_Iterator::_S_iter_concept). */
template <class T> struct Tag1 {};
template <class T> struct Tag2 {};
template <class V>
class View {
public:
    class Iter {
        static constexpr auto concept_of()
        {
            if constexpr (sizeof(V) > 2)
                return Tag1<V>{};
            else
                return Tag2<V>{};
        }
    public:
        using iterator_concept = decltype(concept_of());
    };
    Iter begin() { return Iter(); }
};
int main()
{
    View<long> v;
    View<long>::Iter::iterator_concept c = Tag1<long>{};
    (void)v.begin();
    (void)c;
    return 0;
}
