/* diag-vxx-flags: -std=c++20 -fsema2 */
/* implicit members deleted by a member of an anonymous union or struct */
struct S { S(); S(const S &); ~S(); int s; }; struct ND { ND() = delete; ND(int); ND(const ND &) = delete; ~ND(); int n; };
struct A { union { struct { S s; int q; }; int i; }; A() : i(1) { } ~A() { } }; void ta(A &a) { A b(a); }
struct B { struct { ND n; }; B() : n(1) { } }; void tb(B &b) { B c(b); }
struct C { union { struct { S s; int q; }; int i; }; }; void tc() { C c; }
struct D { struct { union { S s; }; }; }; void td() { D d; }
struct F { union { struct { S s; int q; }; int i; }; F() : i(1) { } }; F *tf(); void tg() { F f; }
struct G { struct { ND n; }; }; void tg1() { G g; }
struct ND2 { ~ND2() = delete; }; struct H { struct { ND2 n; }; }; void th() { H h; }
struct K { union { S s; S r; }; K &operator=(K &&) = default; K() {} ~K() {} }; void tk(K &a, K &b) { a = b; }
struct L { struct { const int c; }; }; void tl(L &a, L &b) { a = b; }
struct M { union { S s; const int c; }; M() {} ~M() {} }; void tm(M &a, M &b) { a = b; }
