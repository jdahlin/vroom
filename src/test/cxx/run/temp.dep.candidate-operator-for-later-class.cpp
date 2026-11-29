// [temp.dep.candidate]/1: an operator found by argument-dependent lookup for a
// class declared after the template is a candidate (node-aux-data.h:43).
namespace n {
struct Other {};
inline bool operator!=(const Other &, const Other &) { return false; }
template <class T> struct Aux {
    T v;
    bool set(T const &d) { if (v != d) { v = d; return true; } return false; }
};
struct Origin {
    int a;
    bool operator==(const Origin &o) const { return a == o.a; }
};
inline bool operator!=(const Origin &x, const Origin &y) { return !(x == y); }
}
int main() { n::Aux<n::Origin> x{{1}}; if (!x.set({2}) || x.set({2})) return 1; return 0; }
