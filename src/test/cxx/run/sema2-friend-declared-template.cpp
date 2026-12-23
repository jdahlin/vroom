/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.friend]/1: a class template first declared by a friend
   declaration in another class template (libstdc++'s _Rb_tree, befriended
   by _Node_handle): its members are defined with its own parameters */
template <class V> struct Handle {
    template <class K, class W> friend class Tree;
    V held;
};
template <class A, class B = int> class Tree {
public:
    B total = 0;
    void add(A a);
    template <class I> void add_all(I first, I last);
};
template <class A, class B> void Tree<A, B>::add(A a) { total += a; }
template <class A, class B>
template <class I>
void Tree<A, B>::add_all(I first, I last)
{
    for (; first != last; ++first)
        add(*first);
}
int main()
{
    int values[3] = {1, 2, 3};
    Tree<int> tree;
    Handle<int> handle{4};
    tree.add(handle.held);
    tree.add_all(values, values + 3);
    return !(tree.total == 10);
}
