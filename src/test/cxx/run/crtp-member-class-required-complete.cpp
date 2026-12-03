/* [temp.inst]/2: a member class of a specialization whose argument is being
   defined (CRTP) is defined where a trait or sizeof requires it complete
   (llvm's PostOrderTraversalBase<D>::StackEntry in a SmallVector) */
template <class T> struct vec {
    static_assert(__is_constructible(T, int), "");
    static_assert(sizeof(T) == 2 * sizeof(int), "");
    T item;
};
template <class D, class N> struct base {
    struct entry {
        N node;
        int extra;
        entry(N n) : node(n), extra(n + 1) {}
    };
    vec<entry> stack{entry(4)};
    int sum() const { return stack.item.node + stack.item.extra; }
};
struct walker : base<walker, int> {};
int main() { return walker().sum() == 9 ? 0 : 1; }
