/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.friend], [temp.inst]/3: friends a class template defines, one per
   specialization, and friend templates declared before any other
   declaration of them */
namespace n
{
template<class T> class Box {
    T held;

  public:
    void set(T value) { held = value; }
    friend int operator+(const Box &a, const Box &b) {
        return static_cast<int>(a.held) + static_cast<int>(b.held);
    }
    friend int peek(Box &b) { return static_cast<int>(b.held); }
};
class Secret {
    int value = 40;
    template<class T> friend int read(const Secret &s, T extra);
    template<class T> friend struct Peeker;
};
template<class T> int read(const Secret &s, T extra) {
    return s.value + extra;
}
template<class T> struct Peeker {
    int peek(const Secret &s) { return s.value; }
};
}
int main() {
    n::Box<int> a, b;
    n::Box<char> c, d;
    a.set(3);
    b.set(3);
    c.set('a');
    d.set('b');
    n::Secret s;
    n::Peeker<char> p;
    return a + b == 6 && c + d == 'a' + 'b' && peek(a) == 3 && peek(c) == 'a' &&
                   n::read(s, 2) == 42 && p.peek(s) == 40
               ? 0
               : 1;
}
