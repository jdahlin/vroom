// [temp.friend]/1, /3: friend templates of a class and of a class template:
// declared before, after or only there, and defined in the class.
template <class T> class Box;
template <class T> T peek(const Box<T> &b);
template <class T> class Box {
    T v;
  public:
    Box(T v) : v(v) {}
    template <class U> friend class Box;
    template <class U> friend U peek(const Box<U> &);
    template <class U> friend int sum(const Box<T> &a, const Box<U> &b) { return a.v + b.v; }
    template <class U> friend void set(Box<T> &a, U u);
    template <class U> int get(const Box<U> &o) const { return o.v; }
};
template <class T> T peek(const Box<T> &b) { return b.v; }
template <class U> void set(Box<int> &a, U u) { a.v = u; }
struct Plain {
    Plain(int i) : i(i) {}
    template <class U> friend int plain(const Plain &p, U u) { return p.i + u; }
    template <class U> friend int later(const Plain &p, U u);
    template <class A, class B> friend struct Late;
  private:
    int i;
};
template <class U> int later(const Plain &p, U u) { return p.i * u; }
template <class A, class B> struct Late { static int f(const Plain &p) { return p.i; } };
int main() {
    Box<int> a(3); Box<short> b(4);
    if (peek(a) != 3 || peek(b) != 4) return 1;
    if (sum(a, b) != 7 || sum(b, a) != 7) return 2;
    set(a, 'a'); if (peek(a) != 'a') return 3;
    if (a.get(b) != 4) return 4;
    Plain p(5);
    if (plain(p, 2L) != 7 || later(p, 2) != 10 || Late<int, int>::f(p) != 5) return 5;
}
