// [temp.mem.func]/1, [temp.class.spec]/6: a member, defined outside its class, of a partial specialization that is
// declared in a namespace around the template's, which a using-directive names the template in (LLVM's
// MemProfContextDisambiguation.cpp: DOTGraphTraits)
namespace library {
template <class T> struct Traits {
    static int kind;
    int size() { return 1; }
};
template <class T> int Traits<T>::kind = 1;
} // namespace library
using namespace library;

template <class A, class B> struct Graph {};
template <class A, class B> struct Traits<const Graph<A, B> *> {
    static int kind;
    int size();
};
template <class A, class B> int Traits<const Graph<A, B> *>::kind = 2;
template <class A, class B> int Traits<const Graph<A, B> *>::size() { return sizeof(A) + sizeof(B); }

int main()
{
    bool right = Traits<int>::kind == 1 && Traits<int>().size() == 1 && Traits<const Graph<char, short> *>::kind == 2 &&
                 Traits<const Graph<char, short> *>().size() == 3;
    return right ? 0 : 1;
}
