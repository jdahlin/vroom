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
int main()
{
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
