// [class.friend]/2, [temp.inst]/3: a member template's friend that is the class
// template around it is that class's specialization, whose nested classes have
// its access too (mdds's rtree)
extern "C" int printf(const char *, ...);

template <class Key> class Tree
{
  public:
    template <class Node> class Results
    {
        friend class Tree;

      protected:
        using Store = Node *;
        Store store;
        static int hidden() { return sizeof(Node); }
    };
    class Found : public Results<const Key>
    {
    };
    template <class Self, class Position> class IteratorBase
    {
      protected:
        Position position;
    };
    class Iterator : public IteratorBase<Iterator, typename Found::Store>
    {
        using Store = typename Found::Store;
        friend class Tree;

      public:
        const Key &operator*() const { return *this->position; }
        static int size() { return Results<const Key>::hidden(); }
    };
    Iterator first(const Key &key)
    {
        Found found;
        found.store = &key;
        Iterator at;
        at.position = found.store;
        return at;
    }
};

int main()
{
    Tree<short> tree;
    short key = 7;
    Tree<short>::Iterator at = tree.first(key);
    printf("%d %d\n", *at, at.size());
}
