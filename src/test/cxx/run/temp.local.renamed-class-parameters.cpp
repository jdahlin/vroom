// [temp.local]/1, [basic.scope.temp]/1: a member of a class template defined
// outside it may name the template's parameters otherwise than the class, even
// swapped; its own names are the ones in scope (abseil's btree_iterator, V8's
// TaggedArrayBase).
template <class Node, class Ref>
struct It {
    int size();
    int swapped();
    Node *start();
    using self = It;
    self again();
    template <class X> int both(X);
    static int count;
};
template <class N, class R>
int It<N, R>::size() { N n{}; R r{}; return int(sizeof(n)) * 10 + int(sizeof(r)); }
template <class Ref, class Node>
int It<Ref, Node>::swapped() { return int(sizeof(Ref)) * 10 + int(sizeof(Node)); }
template <class N, class R>
N *It<N, R>::start() { return nullptr; }
template <class N, class R>
typename It<N, R>::self It<N, R>::again() { self s; return s; }
template <class N, class R>
template <class Y>
int It<N, R>::both(Y) { return int(sizeof(N)) * 100 + int(sizeof(R)) * 10 + int(sizeof(Y)); }
template <class A, class B>
int It<A, B>::count = int(sizeof(A)) + int(sizeof(B));
int main() {
    It<char, int> i;
    if (i.size() != 14) return 1;
    if (i.swapped() != 14) return 2;
    if (i.start()) return 3;
    i.again();
    if (i.both(short(0)) != 142) return 4;
    if (It<char, int>::count != 5) return 5;
    return 0;
}
