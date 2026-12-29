module;
#include <string.h>
module linked;
import :range;
import :rules;
extern "C++" { namespace n {
struct Again { int f(Rules &r) { return Early().g(r); } };
int friends_last() { Rules r; return Range().f(r) + Again().f(r) + use(r) + Box<Rules>().h(r) + boxed(r, r); }
/* `import` that starts a line and is no directive */
void Range::go() { if (!k)
        import(1, 2);
    import(3, 4); }
void Range::import(int a, int b) { k += a * b; }
const char *import(int) { return __func__; }
int imported() { Range r; r.go(); return r.k + strcmp(import(1), "import"); }
int locals() { return holds(3, true) + unwrap(Wrapped<int>{5}) + elsewhere(Wrapped<int>{6}); }
int names() {
    const char *out[2];
    visited(Element(), out);
    if (strcmp(out[0], "const char *n::plain(const Element &)")) return 1;
    if (strcmp(out[1], "auto n::closure(const Element &)::(lambda)::operator()(int) const")) return 2;
    int x = 3;
    auto [p, made] = emplaced(&x);
    return *p + made - 4;
}
} }
