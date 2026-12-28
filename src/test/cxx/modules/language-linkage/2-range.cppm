module linked:range;
extern "C++" { namespace n {
class Rules;
class Range { public: int f(Rules &r); void go(); void import(int, int); int k = 0; };
struct Early { int g(Rules &r); };
int use(Rules);
template <class T> struct Box { int h(T &r) { return r.secret(); } };
template <class T> int boxed(T r, Rules &) { return r.secret(); }
using Hidden = int;
inline int helper(int x) { return x + 1; }
/* its friends are the global module's, as it is */
template <class T> struct Wrapped { T t; friend int unwrap(Wrapped w) { return w.t; } friend int elsewhere(Wrapped w); };
int elsewhere(Wrapped<int>);
/* a local class of a function first needed by the importer */
template <class V> int each(int s, V &&v) { int r = v(s); if (s > 0) r += v(s - 1); return r; }
inline int holds(int s, bool b) {
    struct Inner { bool b; int n; int operator()(int x) { if (x > 1) return n + holds(x - 1, b); return n + b; } };
    Inner i{b, 1};
    return each(s, i);
}
} }
