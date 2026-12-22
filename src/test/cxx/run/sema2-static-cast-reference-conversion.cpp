/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [expr.static.cast]/4, [over.match.ref], [dcl.init.aggr]/16: a cast to a
   reference by a conversion function, to its lvalue and to a temporary of
   the value, and an aggregate's element of class type given by one; the
   subscript and the call of an object by its conversion functions beside
   operator functions of other classes */
struct K {
    int v;
};
struct A {
    int n;
    operator int &() { return n; }
};
struct B {
    int n;
    explicit operator int() const { return n * 2; }
};
struct ToK {
    int n;
    operator const K &() const
    {
        static K made{0};
        made.v = n + 1;
        return made;
    }
};
struct Pair {
    K first;
    int last;
};
struct Numbers {
    int *p;
    operator int *() const { return p; }
};
struct Letters {
    int operator[](int i) const { return i + 40; }
};
struct Index {
    int i;
    operator int() const { return i; }
};
int twice(int x)
{
    return 2 * x;
}
struct Callable {
    using P = int (*)(int);
    operator P() const { return twice; }
};
int main()
{
    A a{3};
    static_cast<int &>(a) = 9;
    if (a.n != 9)
        return 1;
    B b{4};
    const int &c = static_cast<const int &>(b);
    int &&d = static_cast<int &&>(b);
    if (c != 8 || d != 8)
        return 2;
    ToK t{5};
    if (static_cast<const K &>(t).v != 6)
        return 3;
    Pair pair{t, 2};
    if (pair.first.v != 6 || pair.last != 2)
        return 4;
    int array[3] = {1, 2, 3};
    Numbers numbers{array};
    Index two{2};
    if (numbers[1] != 2 || numbers[two] != 3 || array[two] != 3)
        return 5;
    if (Letters()[two] != 42)
        return 6;
    if (Callable()(21) != 42)
        return 7;
    return 0;
}
