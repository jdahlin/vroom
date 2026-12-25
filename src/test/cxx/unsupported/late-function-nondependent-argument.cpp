/* cxx-unsupported: dump */
/* [temp.dep.candidate]/1: whether the arguments depend is not clear from
   names that occur in them (sizeof t, a member of a type of its own): a
   better function declared after the template is refused, not called */
namespace N {
struct S {
    int v;
};
inline int f(const S &) { return 1; }
template <class T> struct G {
    S s{1};
    int g() { return f(this->s); }
};
template <class T> int h(T t)
{
    auto q = S{int(sizeof t)}, *z = &q;
    return f(*z);
}
inline int f(S &) { return 2; }
}
int member() { return N::G<int>().g(); }
int value() { return N::h(1); }
