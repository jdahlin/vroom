/* A string literal assigned to a char *: [diff.cpp11.lex] took the conversion away, clang and GCC
 * keep it with a warning, for assignment as for initialization (llvm-test-suite's bigfib).
 * An unscoped enumerator as a bool template argument, in a template: its value is 0 or 1 and known
 * at instantiation ([expr.const]/10; llvm-test-suite's spirit, Boost's type_with_alignment). */
extern "C" int printf(const char *, ...);
template <bool found, class T> struct Helper {
    typedef T type;
    enum { value = 1 };
};
template <class T> struct Helper<true, T> {
    typedef char type;
    enum { value = 0 };
};
template <class T> struct Lower {
    enum { found0 = false };
    typename Helper<found0, T>::type t0;
    enum { found1 = Helper<found0, T>::value };
    typename Helper<found1, T>::type t1;
};
struct Named {
    char *name;
};
int main(int, char **argv)
{
    Named n;
    n.name = "first";
    argv[0] = "second";
    Lower<long long> x;
    printf("%s %s %d %d\n", n.name, argv[0], static_cast<int>(sizeof x.t0),
           static_cast<int>(sizeof x.t1));
    return 0;
}
