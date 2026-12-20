/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.class]: class templates sema2 analyses: declared, defined,
   members that do not depend on the parameters, defaults merged */
template <class T> struct A;
template <class T> struct A {
    int x;
};
template <class T, int N = 3> class B {
    int b;
    struct Inner {
        int i;
    } inner;
};
template <class T = int> union U;
template <class T> union U {
    long l;
};
namespace N {
template <class> struct C {
};
}
int main()
{
    return 0;
}
