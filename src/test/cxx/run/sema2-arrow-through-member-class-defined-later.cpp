/* [temp.dep.type]/6, /9: `->` on an object of a member class of a template,
   which is defined after the template or has a dependent base, is each
   specialization's to look up.  Boost.PropertyTree's iterators */
struct Pair {
    int first, second;
};

template <class Derived> struct Facade {
    Pair pair{3, 4};
    Pair *operator->() { return &pair; }
};

template <class K> struct Tree {
    class Iterator;
    Iterator find() const;
    int member() const
    {
        Iterator i = find();
        return i->second;
    }
    int through_reference(Iterator &i) const { return i->first; }
};
template <class K> class Tree<K>::Iterator : public Facade<Iterator>
{
};
template <class K> typename Tree<K>::Iterator Tree<K>::find() const
{
    return Iterator();
}

int main()
{
    Tree<int> tree;
    Tree<int>::Iterator i;
    i.pair.first = 7;
    if (tree.member() != 4)
        return 1;
    if (tree.through_reference(i) != 7)
        return 2;
    return 0;
}
