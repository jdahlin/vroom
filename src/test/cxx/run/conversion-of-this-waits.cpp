/* cxx-run-flags: -std=c++20 */
/* [temp.dep.expr]/2: `this` is type-dependent in a class template: nothing is converted to the class before the
   arguments are known (a member never used may hold what no argument makes right) */
template <class T> struct Iterator {
    T *at;
    Iterator(T *p) : at(p) {}
    Iterator operator++(int)
    {
        auto copy = this;
        ++*this;
        return copy;
    }
    Iterator &operator++()
    {
        ++at;
        return *this;
    }
    Iterator self() { return this; }
};
struct Node {
    Node *next;
    int n;
};
template <class T> struct Link : Node {
    Link(Node *p) : Node{p, 2} {}
    Link linked() { return this; }
    static int next_of(Link l) { return l.next->n; }
    int own() { return next_of(this); }
};
int main()
{
    int values[2] = {1, 2};
    Iterator<int> it(values);
    ++it;
    Node head{nullptr, 9};
    Link<int> link(&head);
    return *it.at != 2 || link.linked().next != &link || link.own() != 2;
}
