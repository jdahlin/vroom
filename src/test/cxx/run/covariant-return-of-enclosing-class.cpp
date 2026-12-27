/* [class.virtual]/8: a covariant return type may be the class being defined around the overriding function's: the
   pointer's adjustment to the base is only known once that class is complete */
struct Other {
    virtual ~Other() {}
    int other = 7;
};
struct Node {
    virtual ~Node() {}
    int id = 0;
};
struct Iterator {
    virtual ~Iterator() {}
    virtual Node *get() const = 0;
    virtual Node &operator*() const = 0;
};
class Tree : public Other, public Node
{
  public:
    struct Children : Iterator {
        Tree *at;
        explicit Children(Tree *at) : at(at) {}
        Tree *get() const override { return at; }
        Tree &operator*() const override;
        struct Deeper : Iterator {
            Tree *at = nullptr;
            Tree *get() const override { return at; }
            Tree &operator*() const override { return *at; }
        };
    };
    long payload[3] = {1, 2, 3};
};
Tree &Tree::Children::operator*() const
{
    return *at;
}
/* the functions after the covariant one, a class derived from it in the enclosing class, and one two classes deep */
template <class T> struct Forest : Other, Node {
    struct Walk : Iterator {
        Forest *at = nullptr;
        Forest *get() const override { return at; }
        Forest &operator*() const override { return *at; }
        virtual int after() const { return 10; }
        struct Inner : Iterator {
            Forest *at = nullptr;
            Forest *get() const override { return at; }
            Walk *walk = nullptr;
            Forest &operator*() const override { return *at; }
            virtual int last() const { return 30; }
        };
    };
    struct Backwards : Walk {
        int after() const override { return 20; }
        virtual int more() const { return 21; }
    };
    T payload = 9;
};
int through(const Iterator &i, Node *expected)
{
    return i.get() == expected && &*i == expected;
}
int main()
{
    Forest<short> forest;
    Forest<short>::Backwards backwards;
    Forest<short>::Walk::Inner inner;
    backwards.at = inner.at = &forest;
    if (!through(backwards, &forest) || !through(inner, &forest))
        return 5;
    const Forest<short>::Walk &walk = backwards;
    if (walk.after() != 20 || backwards.more() != 21 || inner.last() != 30 || walk.get()->payload != 9)
        return 6;
    Tree tree;
    tree.id = 42;
    Tree::Children children(&tree);
    Tree::Children::Deeper deeper;
    deeper.at = &tree;
    const Iterator &a = children;
    const Iterator &b = deeper;
    if (a.get() != static_cast<Node *>(&tree) || &*a != static_cast<Node *>(&tree))
        return 1;
    if (b.get()->id != 42 || (*b).id != 42)
        return 2;
    if (children.get()->payload[2] != 3 || (*children).other != 7)
        return 3;
    return deeper.get() != &tree;
}
