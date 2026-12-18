// Boost.PropertyTree ptree_implementation.hpp: a member class of a class
// template defined outside it with renamed template parameters (K, D, C for
// Key, Data, Comp) that its body uses.
template <class It> struct rev { It i; rev() : i() {} explicit rev(It b) : i(b) {} };
template <class Key, class Data, class Comp>
struct bp {
    struct iterator { int x; iterator() : x(3) {} };
    class reverse_iterator;
};
template <class K, class D, class C>
class bp<K, D, C>::reverse_iterator : public rev<iterator> {
public:
    K k;
    reverse_iterator() : k(4) {}
    explicit reverse_iterator(typename bp<K, D, C>::iterator b) : rev<iterator>(b), k(D()) {}
    D data() const { return D(7); }
};
int main()
{
    bp<int, long, char>::reverse_iterator r;
    bp<int, long, char>::reverse_iterator q((bp<int, long, char>::iterator()));
    return r.k + r.i.x + static_cast<int>(r.data()) == 14 && q.k == 0 ? 0 : 1;
}
