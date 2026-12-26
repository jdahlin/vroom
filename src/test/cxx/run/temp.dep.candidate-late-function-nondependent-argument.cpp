/* [temp.dep.candidate]/1: a call whose arguments do not depend is bound where
   the template is defined: not to a better function declared later */
//% flags -std=c++20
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
int main() { return member() != 1 || value() != 1; }
