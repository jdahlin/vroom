/* -Wreturn-type after what never returns: each spelling of noreturn, and destructors */
/* diag-vxx-flags: -std=c++23 -Wall -Wno-unused */
struct W { void stop() __attribute__((noreturn)); __attribute__((noreturn)) void halt(); }; int x(W w) { w.stop(); } int x2(W w) { w.halt(); }
struct U { ~U() __attribute__((noreturn)); int a; }; int s() { U u; }
struct U2 { __attribute__((noreturn)) ~U2(); int a; }; int s2() { U2 u; }
template <class T> struct G { [[noreturn]] void f(); [[noreturn]] ~G(); [[noreturn]] static T h(); }; int g(G<int> *p) { p->f(); } int g2() { G<int> a; } int g3() { G<int>::h(); }
template <class T> [[noreturn]] void ft(T); int g4() { ft(1); }
struct K { [[noreturn]] K(int); K(); }; int k() { K q(1); } int k2() { K q; }
int k3() { []() __attribute__((noreturn)) { __builtin_trap(); }(); }
void (*fp)(int) __attribute__((noreturn)); int k4() { fp(1); }
struct Ops { void (*die)(int) __attribute__((noreturn)); void (*live)(int); }; int k5(Ops *o) { o->die(1); } int k6(Ops *o) { o->live(1); }
int k8(void (*live)()) { live(); } int k9() { (*fp)(2); }
int k10() { void (*stop)() __attribute__((noreturn)) = 0; stop(); }
