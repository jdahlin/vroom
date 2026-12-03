// [temp.expl.spec]/7, [class.mfct]/1: an explicit specialization of a member
// of a member class, template<> C<A>::Iter::f(), is never instantiated from
// the template's definition of C<T>::Iter::f (llvm's
// CallStack<MDNode, ...>::CallStackIterator).
struct Node {
    int v;
};

template <class T> struct Stack {
    struct Iter {
        const T *n;
        int step;
        Iter(const T *n, bool end);
        int get();
    };
    int first() const;
    const T *n;
};

template <class T> Stack<T>::Iter::Iter(const T *n, bool end) : n(n), step(0)
{
    if (end)
        step = n->no_such;
    else
        step = n->none;
}

template <class T> int Stack<T>::Iter::get()
{
    return n->no_such_member;
}

template <class T> int Stack<T>::first() const
{
    return n->no_such_member;
}

template <> Stack<Node>::Iter::Iter(const Node *n, bool end);
template <> int Stack<Node>::Iter::get();
template <> int Stack<Node>::first() const;

template <> Stack<Node>::Iter::Iter(const Node *n, bool end) : n(n), step(end)
{
}

template <> int Stack<Node>::Iter::get()
{
    return n->v + step;
}

template <> int Stack<Node>::first() const
{
    return n->v;
}

int main()
{
    Node node{40};
    Stack<Node> s{&node};
    Stack<Node>::Iter it(&node, true);
    if (it.get() != 41)
        return 1;
    if (s.first() != 40)
        return 2;
    return 0;
}
