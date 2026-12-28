// A module's own names with C++ language linkage, as a project moved to modules has them.
module;
#include "library.h"
module linked:rules;
extern "C++" { namespace n {
class Rules {
    friend class Range;
    friend struct Early;
    friend int use(Rules);
    template <class T> friend struct Box;
    template <class T> friend int boxed(T, Rules &);
    int secret() { return 4; }
};
template <class... F> struct Overloaded : F... { using F::operator()...; };
struct One {};
struct Many {};
inline const char *name(std::source_location at = std::source_location::current()) { return at.function_name(); }
struct Element {
    const char *named(std::source_location at = std::source_location::current()) const { return at.function_name(); }
    template <class V> void visit(V v) const { v(One()); v(Many()); }
};
/* first needed in a lambda of a template's specialization */
inline const char *plain(const Element &e) { return e.named(); }
inline const char *closure(const Element &e) { return [&](int) { return e.named(); }(1); }
template <class Out> void visited(Element e, Out *out) {
    e.visit(Overloaded{[&](One) { out[0] = plain(e); }, [&](Many) { out[1] = closure(e); }});
}
inline std::pair<int *, bool> emplaced(int *p) { return {p, true}; }
} }
