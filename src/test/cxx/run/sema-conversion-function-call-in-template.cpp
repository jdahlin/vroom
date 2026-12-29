/* [class.conv.fct]/1, [temp.dep.type]/5: a conversion function of the
   current instantiation, called by its name.  Boost.MultiIndex's
   ordered_index_node */
enum Color { Red, Black };

template <class T> struct Node {
    typedef Node *pointer;
    struct Reference {
        Color color;
        pointer parent;
        operator Color() const { return color; }
        operator pointer() const { return parent; }
        Reference &operator=(Color c)
        {
            color = c;
            return *this;
        }
        Reference &operator=(pointer p)
        {
            parent = p;
            return *this;
        }
        Reference &operator=(const Reference &from)
        {
            operator=(from.operator Color());
            return operator=(from.Reference::operator pointer());
        }
    };
    static Color of(const Reference *from) { return from->operator Color(); }
};

int main()
{
    Node<int> node;
    Node<int>::Reference a{Black, &node};
    Node<int>::Reference b{Red, nullptr};
    b = a;
    if (b.color != Black || b.parent != &node)
        return 1;
    return Node<int>::of(&b) != Black;
}
