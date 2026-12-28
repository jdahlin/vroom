/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* [class.conv.fct], [over.match.conv], [over.match.ref], [conv]/5: what no
   conversion function converts, ambiguous, explicit, deleted and
   inaccessible ones, and declarations of conversion functions that are
   ill-formed */
struct N { }; struct E { explicit constexpr operator int() const { return 1; } }; struct T { operator int() const; operator long() const; };
struct Del { operator int() const = delete; }; struct Prv { private: operator int() const; }; class Pro { protected: operator int() const; };
struct NC { operator int(); }; struct Rf { operator int &&(); }; struct Dbl { operator double() const; };
struct K { K(int); }; struct ToK { operator int() const; }; struct K2 { operator K() const; }; struct A1 { A1(const struct A2 &); }; struct A2 { operator A1() const; };
struct EK { explicit operator K() const; };
void a1(N n) { n.operator int(); }
void a2(E e) { int i = e; }
void a3(T t) { double q = t; }
void a4(E e) { int &r = e; }
void a5(E e) { bool b = e; }
void a6(N n) { !n; }
void a7(N n) { n && n; }
void a8(N n) { while (n) ; }
void a9(E e) { int *p = e; }
void b1(E e) { +e; }
void b2(E e) { e + 1; }
void b3(T t) { t + 1; }
void b4(E e) { ++e; }
void b5(E e) { *e; }
void b6(E e) { e[1]; }
void b7(N n) { (void)static_cast<int>(n); }
void b8(N n) { (void)(int)n; }
void b9(E e) { (void)reinterpret_cast<int>(e); }
void c1(Del d) { int i = d; }
void c2(Prv d) { int i = d; }
void c3(Pro d) { int i = d; }
void c4(const NC n) { int i = n; }
void c5(Rf r) { int &i = r; }
void c6(ToK k) { K x = k; }
void c7(ToK k) { K x(k); }
void c8(K2 k) { K x = k; K y(k); const K &z = k; K &w = k; }
void c9(A2 a) { A1 x = a; }
void d1(A2 a) { A1 x(a); }
void d2(EK e) { K k(e); }
void d3(EK e) { K k = e; }
void d4(EK e) { K k{e}; }
void d5(EK e) { K k = {e}; }
void d6(Dbl d) { int i{d}; }
void d7(Dbl d) { int *p; p + d; }
void d8(Dbl d) { d % 2; }
void d9(T t) { t(1); }
void e1(E e) { for (; e;) ; }
int e3(E e) { return e; }
int e4(N n) { return n; }
void e5(N n) { int i{n}; }
void e6(N n) { const int &r = n; }
void e7(N n) { int &&r = n; }
void e8(Dbl d) { d += 1; }
void e9(Dbl d) { ~d; }
struct F1 { int operator int(); };
struct F2 { static operator int(); };
struct F3 { operator int(int); };
struct F4 { typedef int A[3]; operator A(); };
struct F5 { typedef int A(); operator A(); };

struct F6 { operator int(); operator int(); };
struct F7 { operator int(); int operator()(); operator int() const; operator long(); };
struct F8 { template <class T> operator auto() const { return 1; } };
struct F9 { operator auto() -> short; };
struct G1 { operator int() const; }; G1::operator long() const { return 1; }
struct G2 { virtual operator int() const; virtual operator long() const = 0; }; struct G3 : G2 { operator int() const override; operator short() const override; };
struct G4 { friend N::operator int(); };
struct G5 { operator void() const; operator G5() const; operator const G5 &() const; };
struct G6 { operator int(...); };
struct G7 : N { using N::operator int; };
