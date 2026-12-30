/* diag-vxx-flags: -std=c++20 */
/* [basic.lookup.argdep]/4: V's pick and the enclosing N's take part alike */
namespace N {
inline namespace V {
struct X {};
int pick(X*) { return 1; }
}
int pick(X*) { return 2; }
inline namespace V {
int probe(X* p) { return pick(p); }
}
}
