/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: function templates overloaded ([temp.over.link]/7: another
   function type or template-head is another template), redeclared (a
   declaration, then a definition naming its parameters anew), overloaded
   by a function ([over.match.best]/2.4: the function preferred) and
   ordered ([temp.func.order]: the more specialized preferred, /9 by a
   reference's cv-qualifiers) */
template <class T> int f(T) { return 1; }
template <class T> int f(T *) { return 2; }
template <class T> int g(T, T) { return 4; }
template <class T, class U> int g(T, U) { return 5; }
template <class T> int h(T);
template <class U> int h(U u) { return 6; }
template <class T> struct V { T t; };
template <class T> int k(T) { return 7; }
template <class T> int k(V<T>) { return 8; }
template <class T> int m(const T &) { return 9; }
template <class T> int m(T &) { return 10; }
int f(int) { return 3; }
struct S {
    template <class T> static int size(T) { return sizeof(T); }
    template <class T> int get(T) { return 1; }
    template <class T> int get(T *) { return 2; }
};
int main()
{
    int i = 0;
    double d = 0;
    V<int> v;
    const int ci = 0;
    S s;
    if (f(d) != 1 || f(&i) != 2 || f(i) != 3)
        return 1;
    if (g(i, i) != 4 || g(i, d) != 5 || h(i) != 6)
        return 2;
    if (k(v) != 8 || k(i) != 7 || m(i) != 10 || m(ci) != 9)
        return 3;
    if (S::size(1.0) != 8 || s.get(i) != 1 || s.get(&i) != 2)
        return 4;
    return 0;
}
