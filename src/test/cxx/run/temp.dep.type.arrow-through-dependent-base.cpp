// [temp.dep.type]/6, /9: -> on a member class of the template being defined,
// whose operator-> is a dependent base's, waits for the specialization, whether
// the member class is defined before the use or after it (Boost.PropertyTree's
// iterators)
struct Pair {
    int first, second;
};
template <class Derived> struct Facade {
    const Pair *operator->() const
    {
        return &static_cast<const Derived *>(this)->pair;
    }
    const Pair &operator*() const
    {
        return static_cast<const Derived *>(this)->pair;
    }
};
template <class K> struct Tree {
    class iterator;
    iterator find();
    int early()
    {
        iterator found = find();
        return found->second + (*found).second;
    }
    int late();
    template <class U> int member(U)
    {
        return find()->second;
    }
};
template <class K>
class Tree<K>::iterator : public Facade<typename Tree<K>::iterator>
{
  public:
    Pair pair;
};
template <class K> typename Tree<K>::iterator Tree<K>::find()
{
    iterator made;
    made.pair = {1, 2};
    return made;
}
template <class K> int Tree<K>::late()
{
    iterator found = find();
    return found->first + (*found).first;
}

int main()
{
    Tree<int> tree;
    if (tree.early() != 4)
        return 1;
    if (tree.late() != 2)
        return 2;
    if (tree.member('x') != 2)
        return 3;
    return 0;
}
