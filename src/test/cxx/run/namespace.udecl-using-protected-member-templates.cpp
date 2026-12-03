// [namespace.udecl]/19, [class.access.base]/5: a using-declaration in a
// derived class gives the base's protected static member function templates
// the access of the using-declaration, so a call named through the derived
// class is accessible (llvm's LocalAccess : ilist_detail::NodeAccess).
template <class O> struct Impl {
    int v = 1;
};

struct NodeAccess {
protected:
    template <class O> static Impl<O> *getPrev(Impl<O> &n) { return &n; }
    template <class O> static const Impl<O> *getPrev(const Impl<O> &n)
    {
        return &n;
    }
    template <class O> static int getNext(Impl<O> &n) { return n.v + 1; }
};

struct LocalAccess : NodeAccess {
    using NodeAccess::getNext;
    using NodeAccess::getPrev;
};

int main()
{
    Impl<int> s;
    const Impl<int> &c = s;
    if (LocalAccess::getPrev(s) != &s)
        return 1;
    if (LocalAccess::getPrev(c) != &s)
        return 2;
    if (LocalAccess::getNext(s) != 2)
        return 3;
    return 0;
}
