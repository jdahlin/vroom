// [expr.const]/13, [intro.object]/9: a static constexpr object whose
// constructor stores `this`, also converted to an empty base (abseil's
// btree EmptyNodeType : node_type { node_type *parent; ... parent(this) })
extern "C" int printf(const char *, ...);

struct Self {
    Self *parent;
    int k;
    constexpr Self() : parent(this), k(1) {}
};
constexpr Self self;

struct Empty {
    ~Empty() = default;
    Empty(const Empty &) = delete;

protected:
    Empty() = default;
};

template <class P> struct Tree {
    using field_type = unsigned char;
    struct alignas(8) EmptyNode : Empty {
        Empty *parent;
        field_type position = 0;
        field_type max_count = 1;
        constexpr EmptyNode() : parent(this) {}
    };
    static Empty *empty_node()
    {
        alignas(8) static constexpr EmptyNode node;
        return const_cast<EmptyNode *>(&node);
    }
};

int main()
{
    Empty *e = Tree<int>::empty_node();
    auto *n = static_cast<Tree<int>::EmptyNode *>(e);
    printf("%d %d %d %d\n", self.parent == &self, self.k, n->parent == e,
           n->max_count);
}
