/* [temp.res]/9, [temp.nondep]/1, [temp.dep.candidate]/1: a name in a function
   template's body, analysed for its first specialization, is not bound to
   what the namespace it is looked up in gets after the definition: another
   overload, a better template, what a using-declaration or a using-directive
   written later brings, a name that hides a nominated namespace's */
//% flags -std=c++20
namespace Later {
int f(int) { return 2; }
int g(int) { return 2; }
int ambiguous = 2;
int only_later = 5;
}
namespace Nominated {
struct Hidden {
    char c[8];
};
int hidden = 8;
}
namespace N {
using namespace Nominated;
struct S {};
int f(double) { return 1; }
int g(double) { return 1; }
int h(const S &) { return 1; }
template <class U> int better(U) { return 1; }
template <int K> int numbered(double) { return K; }
int operator<<(S, double) { return 1; }
}
namespace Alias = N;
int f(double) { return 1; }
int g(double) { return 1; }
int ambiguous = 1;

/* unqualified: a later using-directive of the global namespace */
template <class T> int directive(T) { return f(0) * 10 + ambiguous; }
template <class T> int directive_dependent(T a) { return f(a); }
/* qualified, of arguments that do not depend */
template <class T> int qualified(T)
{
    int x = 0;
    return N::f(0) * 10000 + ::g(0) * 1000 + N::g(0) * 100 +
           N::better(&x) * 10 + Alias::f(0);
}
template <class T> int operators(T a)
{
    N::S s;
    return N::operator<<(s, 0) * 10 + N::operator<<(s, a);
}
template <class T> int hides(T) { return int(sizeof(N::Hidden)) + N::hidden; }
/* qualified, of arguments that do: argument-dependent lookup alone finds
   more where it is instantiated, and there is none */
template <class T> int dependent(T a)
{
    auto nested = [&](auto b) { return N::f(b); };
    return N::f(a) * 100 + N::numbered<1>(a) * 10 + nested(a);
}
template <class T> int dependent_object(T a) { return N::h(a); }
template <class T> struct Member {
    int plain() { return N::f(0); }
    int of(T a) { return N::f(a); }
};
/* a using-directive of the body itself is written before the name */
template <class T> int block(T a)
{
    using namespace Later;
    return g(a) * 10 + only_later;
}
/* the functions every translation unit declares */
template <class T> int allocates(T)
{
    void *p = ::operator new(sizeof(T));
    ::operator delete(p);
    return 1;
}

int f(int) { return 2; }
namespace N {
int f(int) { return 2; }
using Later::g;
int h(S &) { return 2; }
template <class U> int better(U *) { return 2; }
template <int K> int numbered(int) { return 2; }
int operator<<(S, int) { return 2; }
struct Hidden {
    char c[40];
};
int hidden = 40;
}
int g(int) { return 2; }
using namespace Later;

int main()
{
    if (directive(0) != 11 || directive_dependent(0) != 1)
        return 1;
    if (qualified(0) != 11111 || operators(0) != 11 || hides(0) != 16)
        return 2;
    if (dependent(0) != 111 || dependent_object(N::S()) != 1)
        return 3;
    if (Member<int>().plain() != 1 || Member<int>().of(0) != 1)
        return 4;
    return allocates(0) != 1 || block(0) != 25;
}
