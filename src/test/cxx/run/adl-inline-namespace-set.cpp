/* [basic.lookup.argdep]/4: an associated inline namespace set is searched
   whole: a call in V whose name V declares finds the enclosing N's better
   overload too, by its argument's class */
namespace N {
inline namespace V {
struct X {};
int pick(void*) { return 1; }
}
int pick(X*) { return 2; }
inline namespace V {
int probe(X* p) { return pick(p); }
}
}
/* ... and the inline namespace's, called in the enclosing one */
namespace M {
struct Y {};
int take(void*) { return 1; }
inline namespace W { int take(Y*) { return 2; } }
int probe(Y* p) { return take(p); }
}
int main() {
    if (N::probe(nullptr) != 2) return 1;
    if (M::probe(nullptr) != 2) return 2;
    return 0;
}
