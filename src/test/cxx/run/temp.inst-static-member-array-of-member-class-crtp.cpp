/* [temp.inst]/3, [dcl.init.list]: the out-of-class definition of a const
   static data member array of a member class, in a class template whose
   argument is the class being defined (CRTP): the member class is defined
   when the array is list-initialized at its use (libc++abi's
   AbstractManglingParser<Derived, Alloc>::Ops[] in cxa_demangle.cpp) */
typedef unsigned long size_t;
struct Node { enum class Prec : unsigned char { Primary, Unary, Assign }; };
template <class D, class A> struct Parser {
  struct Info {
    enum Kind : unsigned char { Prefix, Binary };
    char Enc[2];
    Kind K;
    bool Flag : 1;
    Node::Prec P : 7;
    const char *Name;
    constexpr Info(const char (&E)[3], Kind k, bool f, Node::Prec p, const char *n)
        : Enc{E[0], E[1]}, K{k}, Flag{f}, P{p}, Name{n} {}
  };
  static const Info Ops[];
  static const size_t NumOps;
  int find(const char *e) const {
    for (size_t i = 0; i < NumOps; i++)
      if (Ops[i].Enc[0] == e[0] && Ops[i].Enc[1] == e[1]) return (int)i + (Ops[i].K == Info::Prefix ? 10 : 0);
    return -1;
  }
};
template <class D, class A>
const typename Parser<D, A>::Info Parser<D, A>::Ops[] = {
    {"aN", Info::Binary, false, Node::Prec::Assign, "operator&="},
    {"ad", Info::Prefix, false, Node::Prec::Unary, "operator&"},
};
template <class D, class A>
const size_t Parser<D, A>::NumOps = sizeof(Ops) / sizeof(Ops[0]);
struct X {};
struct Y : Parser<Y, X> {};
int main() { Y p; return p.find("ad") == 11 && p.find("aN") == 0 ? 0 : 1; }
