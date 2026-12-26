/* [temp.res]/9: a function template's body is analysed for its first
   specialization (-fno-check-uninstantiated-templates, the default), with the
   names of its definition: not a better function declared after it, by
   ordinary lookup or by argument-dependent lookup */
//% flags -std=c++20
namespace N {
struct S {
    int v;
};
int f(const S &) { return 1; }
}
int g(int) { return 1; }
template <class T> int plain(T) { return g(1.5); }
template <class T> int associated(T)
{
    N::S s{1};
    return f(s);
}
template <class T> int dependent(T t) { return g(t); }
template <class... Vs> int early(int x) { return sizeof...(Vs) + x; }
template <class T> int first(T) { return 0; }
template <class... Vs> int explicit_arguments(int x) { return early<Vs...>(x); }
int g(double) { return 2; }
namespace N {
int f(S &) { return 2; }
}
struct Late {};
int g(Late) { return 3; }
int main()
{
    if (plain(0) != 1 || associated(0) != 1)
        return 1;
    /* (a dependent call: the functions of the definition, and those its
       arguments' namespaces have where it is instantiated) */
    if (dependent(1.5) != 1 || dependent(Late{}) != 3)
        return 2;
    /* (a body analysed before it declares nothing: its definition is not
       the next one's) */
    return first(0) + explicit_arguments<char, long>(1) != 3;
}
