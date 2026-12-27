// [class.conv.fct]/1: x.operator T() in a class template, x of the current
// instantiation and T not dependent: the call waits for the instantiation with
// its type (Boost.MultiIndex's color_ref, an internal error before)
enum Color { Red, Black };

template <class A> struct Node {
    struct Reference {
        Color *at;
        operator Color() const
        {
            return *at;
        }
        operator const char *() const
        {
            return "reference";
        }
        Reference &operator=(Color color)
        {
            *at = color;
            return *this;
        }
        Reference &operator=(const Reference &other)
        {
            return operator=(other.operator Color());
        }
    };
    Color color;
    operator Color() const
    {
        return color;
    }
    int through(const Node *other)
    {
        return other->operator Color() + other->Node::operator Color();
    }
};

int main()
{
    Color first = Red, second = Black;
    Node<int>::Reference a{&first}, b{&second};
    a = b;
    if (first != Black)
        return 1;
    Node<char> node{Black};
    if (node.through(&node) != 2)
        return 2;
    return 0;
}
