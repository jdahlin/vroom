// The entities of a block are named by the number of their block ([msvc.name]).
int take(int *);
int g();
inline int *a() { static int x = g(); return &x; }
inline int *b(int c) { if (c) { static int x = g(); return &x; } else { static int y = g(); return &y; } }
inline int *b2(int c) { if (c) return nullptr; { static int x; return &x; } }
inline int *c(int n) { for (int i = 0; i < n; i++) { static int x; return &x; } { static int y; return &y; } }
inline int *d(int n) { while (n) { static int x; return &x; } do { static int z; return &z; } while (n); }
inline int *d2(int n) { while (n) n--; do n++; while (n < 5); { static int z; return &z; } }
inline int *e(int n) { switch (n) { case 1: static int x; return &x; } { static int y; return &y; } }
inline int *h(int n) { { } { } static int x; { static int y; g(); if (n) return &y; } return &x; }
inline int *r() { int q[3]{}; for (int i : q) { static int x; return &x; } { static int y; return &y; } }
inline auto l() { struct S { int *m() { static int k; return &k; } }; return S(); }
inline auto lam() { auto p = [] { static int k; return &k; }; auto q = [](int) { static int k; return &k; }; return p() == q(1); }
inline int *cx(int n) { if constexpr (sizeof(int) == 4) { static int x; return &x; } { static int y; return &y; } }
inline int *el(int n) { if (n) n++; else n--; { static int y; return &y; } }
inline int *fo(int n) { for (;n < 5;) n++; { static int y; return &y; } }
void p1(int *const) {} void p2(int[]) {} void p3(int[4]) {} void p4(const int) {}
void p8(int[], int[3], int *, int *const) {}
auto p9() { return 1; } template <class T> auto p10(T) { return 1; } template <class T> decltype(auto) p11(T) { return 1; }
template <class T> auto *p12(T) { return (int*)0; }
struct { int m; } un; typedef struct { int m; } TD; void p13(TD) {} void p14(decltype(un)) {} enum { E1, E2 } ue; void p15(decltype(ue)) {}
struct Q { struct { int i; } mem; enum { K } ek; }; void p16(decltype(Q::mem), decltype(Q::ek)) {}
extern "C" { inline int *cc() { static int x; return &x; } }
void *table[] = {(void*)a,(void*)b,(void*)b2,(void*)c,(void*)d,(void*)d2,(void*)e,(void*)h,(void*)r,(void*)cx,(void*)el,(void*)fo,(void*)cc,(void*)lam,(void*)&p10<int>,(void*)&p11<int>,(void*)&p12<int>};
int *w() { return l().m(); }
inline int *with(int n) { if (int k = n) { static int x; return &x; } while (int j = n) { static int y; return &y; } { static int z; return &z; } }
void *use2 = (void *)with; namespace { int *hidden() { static int x; return &x; } } int *shown() { return hidden(); }
inline int c2() { if constexpr (false) { static int x; return take(&x); } { static int y; return take(&y); } }
inline int c4() { if constexpr (true) { static int x; take(&x); } else { static int z; return take(&z); } { static int y; return take(&y); } }
template <class T> int c5() { if constexpr (sizeof(T) == 1) { static int x; take(&x); } else { static int z; return take(&z); } { static int y; return take(&y); } }
template <class T> int c6(T n) { { static int q; take(&q); } if (n) { static int x; take(&x); } for (T i = 0; i < n; i++) { static int z; return take(&z); } { static int y; return take(&y); } }
int all() { return c2() + c4() + c5<char>() + c6(1) + c6(2L); }

// MANGLE: ??$c5@D@@YAHXZ
// MANGLE: ??$c6@H@@YAHH@Z
// MANGLE: ??$c6@J@@YAHJ@Z
// MANGLE: ??$p10@H@@YA?A_PH@Z
// MANGLE: ??$p11@H@@YA?A_TH@Z
// MANGLE: ??$p12@H@@YAPEA_PH@Z
// MANGLE: ??R<lambda_1>@?0??lam@@YA@XZ@QEBA?A?<auto>@@XZ
// MANGLE: ??R<lambda_2>@?0??lam@@YA@XZ@QEBA?A?<auto>@@H@Z
// MANGLE: ?a@@YAPEAHXZ
// MANGLE: ?all@@YAHXZ
// MANGLE: ?b2@@YAPEAHH@Z
// MANGLE: ?b@@YAPEAHH@Z
// MANGLE: ?c2@@YAHXZ
// MANGLE: ?c4@@YAHXZ
// MANGLE: ?c@@YAPEAHH@Z
// MANGLE: ?cx@@YAPEAHH@Z
// MANGLE: ?d2@@YAPEAHH@Z
// MANGLE: ?d@@YAPEAHH@Z
// MANGLE: ?e@@YAPEAHH@Z
// MANGLE: ?el@@YAPEAHH@Z
// MANGLE: ?fo@@YAPEAHH@Z
// MANGLE: ?g@@YAHXZ
// MANGLE: ?h@@YAPEAHH@Z
// MANGLE: ?k@?1???R<lambda_1>@?0??lam@@YA@XZ@QEBA?A?<auto>@@XZ@4HA
// MANGLE: ?k@?1???R<lambda_2>@?0??lam@@YA@XZ@QEBA?A?<auto>@@H@Z@4HA
// MANGLE: ?k@?1??m@S@?1??l@@YA@XZ@QEAAPEAHXZ@4HA
// MANGLE: ?l@@YA@XZ
// MANGLE: ?lam@@YA@XZ
// MANGLE: ?m@S@?1??l@@YA@XZ@QEAAPEAHXZ
// MANGLE: ?p13@@YAXUTD@@@Z
// MANGLE: ?p16@@YAXU<unnamed-type-mem>@Q@@W4<unnamed-type-ek>@2@@Z
// MANGLE: ?p1@@YAXQEAH@Z
// MANGLE: ?p2@@YAXQEAH@Z
// MANGLE: ?p3@@YAXQEAH@Z
// MANGLE: ?p4@@YAXH@Z
// MANGLE: ?p8@@YAXQEAH0PEAHQEAH@Z
// MANGLE: ?p9@@YA@XZ
// MANGLE: ?q@?2???$c6@H@@YAHH@Z@4HA
// MANGLE: ?q@?2???$c6@J@@YAHJ@Z@4HA
// MANGLE: ?r@@YAPEAHXZ
// MANGLE: ?shown@@YAPEAHXZ
// MANGLE: ?table@@3PAPEAXA
// MANGLE: ?take@@YAHPEAH@Z
// MANGLE: ?use2@@3PEAXEA
// MANGLE: ?w@@YAPEAHXZ
// MANGLE: ?with@@YAPEAHH@Z
// MANGLE: ?x@?1??a@@YAPEAHXZ@4HA
// MANGLE: ?x@?1??cc@@9@4HA
// MANGLE: ?x@?1??h@@YAPEAHH@Z@4HA
// MANGLE: ?x@?3??c@@YAPEAHH@Z@4HA
// MANGLE: ?x@?3??e@@YAPEAHH@Z@4HA
// MANGLE: ?x@?3??r@@YAPEAHXZ@4HA
// MANGLE: ?x@?4???$c5@D@@YAHXZ@4HA
// MANGLE: ?x@?4??b2@@YAPEAHH@Z@4HA
// MANGLE: ?x@?4??b@@YAPEAHH@Z@4HA
// MANGLE: ?x@?4??c4@@YAHXZ@4HA
// MANGLE: ?x@?4??cx@@YAPEAHH@Z@4HA
// MANGLE: ?x@?4??d@@YAPEAHH@Z@4HA
// MANGLE: ?x@?4??with@@YAPEAHH@Z@4HA
// MANGLE: ?x@?5???$c6@H@@YAHH@Z@4HA
// MANGLE: ?x@?5???$c6@J@@YAHJ@Z@4HA
// MANGLE: ?y@?3??fo@@YAPEAHH@Z@4HA
// MANGLE: ?y@?4??c@@YAPEAHH@Z@4HA
// MANGLE: ?y@?4??e@@YAPEAHH@Z@4HA
// MANGLE: ?y@?4??h@@YAPEAHH@Z@4HA
// MANGLE: ?y@?4??r@@YAPEAHXZ@4HA
// MANGLE: ?y@?5??c2@@YAHXZ@4HA
// MANGLE: ?y@?5??el@@YAPEAHH@Z@4HA
// MANGLE: ?y@?6??b@@YAPEAHH@Z@4HA
// MANGLE: ?y@?7???$c5@D@@YAHXZ@4HA
// MANGLE: ?y@?7??c4@@YAHXZ@4HA
// MANGLE: ?y@?7??with@@YAPEAHH@Z@4HA
// MANGLE: ?y@?8???$c6@H@@YAHH@Z@4HA
// MANGLE: ?y@?8???$c6@J@@YAHJ@Z@4HA
// MANGLE: ?z@?5??d2@@YAPEAHH@Z@4HA
// MANGLE: ?z@?6??d@@YAPEAHH@Z@4HA
// MANGLE: ?z@?7???$c6@H@@YAHH@Z@4HA
// MANGLE: ?z@?7???$c6@J@@YAHJ@Z@4HA
// MANGLE: ?z@?8??with@@YAPEAHH@Z@4HA
