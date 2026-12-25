/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.mem], [class.ctor]: constructor templates of a class and of a
   class template, chosen by overload resolution */
struct S {
    int which;
    template<class T> S(T value) : which(sizeof(value)) {}
    S(int, int) : which(100) {}
};
template<class T> struct Box {
    T first;
    int size;
    template<class U> Box(U u) : first(u), size(sizeof(u)) {}
    template<class U, class V> explicit Box(U u, V v)
        : first(u + v), size(0) {}
};
template<class T, class U> struct Pair {
    T a;
    U b;
    template<class X, class Y> Pair(const X &x, const Y &y) : a(x), b(y) {}
};
int by_value(S s) { return s.which; }
int main() {
    S c('a');
    S i(5);
    S two(1, 2);
    S copy = i;
    Box<long> x('a');
    Box<long> y(2, 3);
    char letter = 'a';
    int two_ = 2;
    Pair<int, long> p(letter, two_);
    return c.which == 1 && i.which == 4 && two.which == 100 &&
                   copy.which == 4 && by_value(i) == 4 && x.first == 'a' &&
                   x.size == 1 && y.first == 5 && p.a == 'a' && p.b == 2
               ? 0
               : 1;
}
