/* [temp.dep.constexpr]/2, [temp.arg.nontype]/2: &U::setHash for a parameter
   whose type, T = void (U::*)(unsigned), depends on another parameter is
   value-dependent and checked once an instantiation gives U; for a class
   with no setHash the substitution fails ([temp.deduct]/8) and the other
   check is chosen.  LLVM's MDNode::HasCachedHash, a member template
   defined out of its class and read in an if constexpr. */
template <class T, T> struct SameType;
struct true_type {
    static constexpr bool value = true;
};
struct false_type {
    static constexpr bool value = false;
};

struct Hashed {
    int h;
    void setHash(unsigned x) { h = int(x); }
    int getHash() { return h; }
};
struct Plain {
    int k;
};

template <class N> struct HasHashHere {
    template <class U>
    static true_type check(SameType<void (U::*)(unsigned), &U::setHash> *);
    template <class U> static false_type check(...);
    static constexpr bool value = decltype(check<N>(nullptr))::value;
};
static_assert(HasHashHere<Hashed>::value, "Hashed has setHash");
static_assert(!HasHashHere<Plain>::value, "Plain has none");

struct Node {
    template <class N> struct HasHash;
    template <class N> static int dispatch(N *n)
    {
        if constexpr (HasHash<N>::value)
            return n->getHash();
        return 0;
    }
    int run();
};

template <class N> struct Node::HasHash {
    template <class U>
    static true_type check(SameType<void (U::*)(unsigned), &U::setHash> *);
    template <class U> static false_type check(...);
    static constexpr bool value = decltype(check<N>(nullptr))::value;
};

int Node::run()
{
    Hashed a;
    a.setHash(5);
    Plain b;
    b.k = 9;
    return dispatch(&a) + dispatch(&b);
}

int main()
{
    Node n;
    if (n.run() != 5)
        return 1;
    return 0;
}
