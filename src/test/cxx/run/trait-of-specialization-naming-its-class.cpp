/* [temp.inst]/2, [meta.rel]/5: a trait that needs a specialization complete
   inside the class that is its argument */
extern "C" int printf(const char *, ...);

struct Base {};
template <typename T> struct deleter {};
template <typename T, typename D = deleter<T>> struct owner {
    T *pointer = nullptr;
    D destroy;
};

struct Node {
    static owner<Node> make();
    static_assert(!__is_base_of(Base, owner<Node>));
    static_assert(__is_trivially_copyable(owner<Node>));
    int value = 5;
};

owner<Node> Node::make()
{
    return owner<Node>();
}

int main()
{
    owner<Node> o = Node::make();
    Node n;
    printf("%d %d\n", n.value, o.pointer == nullptr);
    return 0;
}
