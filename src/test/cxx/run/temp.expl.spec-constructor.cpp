// [temp.expl.spec]/1.3: an explicit specialization of a constructor of a class
// template, with a mem-initializer-list and `inline`.
template <class T, int K> struct V {
    V(int x);
    void f();
    T v = 0;
    int w = 0;
};
template <class T, int K> V<T, K>::V(int x) : v(x) {}
template <class T, int K> void V<T, K>::f() { v += 1; }
template <> inline V<long, 1>::V(int x) : v(x + 10), w(1) {}
template <> inline V<int, 2>::V(int x) : w(2) { v = x + 20; }
template <> inline void V<int, 2>::f() { v += 100; }
int main()
{
    V<long, 1> a(1);
    V<int, 2> b(1);
    V<int, 1> c(1);
    b.f();
    c.f();
    if (a.v != 11 || a.w != 1) return 1;
    if (b.v != 121 || b.w != 2) return 2;
    if (c.v != 2 || c.w != 0) return 3;
    return 0;
}
