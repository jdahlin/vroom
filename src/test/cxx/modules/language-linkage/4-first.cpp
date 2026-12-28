module linked;
import :rules;
import :range;
extern "C++" { namespace n {
int Range::f(Rules &r) { return r.secret(); }
int Early::g(Rules &r) { return r.secret(); }
int use(Rules r) { return r.secret(); }
int friends_first() { Rules r; return Range().f(r) + Early().g(r) + use(r) + Box<Rules>().h(r) + boxed(r, r); }
/* (a member of the interface unit's class: a template whose body names what is this unit's) */
struct Own { Hidden h; };
inline int own(Own o) { return o.h; }
template <class T> int Held::f(T t) { Hidden h = t; Own o{h}; auto l = [](auto q) { return own(q) + helper(q.h); }; return l(o) + own(o); }
int elsewhere(Wrapped<int> w) { return w.t; }
int Held::g() { return f(3); }
} }
