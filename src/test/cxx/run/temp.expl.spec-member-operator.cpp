// [temp.expl.spec]/7, [over.oper]/1: an explicit specialization of a member
// operator function of a class template's specialization replaces the
// template's definition, which is never instantiated for it.
struct Node {
    int v;
};

template <class T> struct Box {
    const T *p;
    int operator*() const;
    bool operator==(const Box &other) const;
    struct Iter {
        const T *p;
        int operator*() const;
    };
};

template <class T> int Box<T>::operator*() const
{
    return p->no_such_member;
}

template <class T> bool Box<T>::operator==(const Box &other) const
{
    return p->no_such_member == other.p->no_such_member;
}

template <class T> int Box<T>::Iter::operator*() const
{
    return p->no_such_member;
}

template <> int Box<Node>::operator*() const
{
    return p->v;
}

template <> bool Box<Node>::operator==(const Box &other) const
{
    return p->v == other.p->v;
}

template <> int Box<Node>::Iter::operator*() const
{
    return p->v + 1;
}

int main()
{
    Node a{5}, b{5};
    Box<Node> x{&a}, y{&b};
    Box<Node>::Iter it{&a};
    if (*x != 5)
        return 1;
    if (!(x == y))
        return 2;
    if (*it != 6)
        return 3;
    return 0;
}
