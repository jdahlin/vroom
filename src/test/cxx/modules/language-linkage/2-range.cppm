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
} }
