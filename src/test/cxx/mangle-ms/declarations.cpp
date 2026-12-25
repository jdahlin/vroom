// Members, operators, parameters, variables and templates of many forms.
typedef decltype(sizeof 0) size_t;
namespace { struct An { int m(); }; int An::m() { return 1; } int anf(An*) { return 2; } int av; }
int use() { An a; return a.m() + anf(&a) + (av = 3); }
struct S { S(); S(const S&); S(int, ...); ~S(); S &operator=(const S &); S operator+(const S&) const; operator int() const; operator const char *(); void *operator new(size_t); void operator delete(void *); void *operator new[](size_t); void operator delete[](void*); int operator()(int) const&; int operator()(int) &&; int operator[](int) volatile; static int st; static void sf(); private: void pr(); static void ps(); protected: void pt(); static int ptv; private: static const int prv; public: struct N { void n(); enum E { a }; E e(E); }; };
S::S() {} S::S(const S&) {} S::S(int, ...) {} S::~S() {} S &S::operator=(const S&) { return *this; } S S::operator+(const S&) const { return *this; } S::operator int() const { return 1; } S::operator const char *() { return 0; } void *S::operator new(size_t) { return 0; } void S::operator delete(void*) {} void *S::operator new[](size_t) { return 0; } void S::operator delete[](void*) {} int S::operator()(int) const& { return 1; } int S::operator()(int) && { return 1; } int S::operator[](int) volatile { return 1; }
int S::st; void S::sf() {} void S::pr() {} void S::ps() {} void S::pt() {} int S::ptv; const int S::prv = 1; void S::N::n() {} S::N::E S::N::e(E x) { return x; }
void arrp(int a[], const int b[3], int c[][4], int *const d, void f(int), S s, S &r, S &&rr, const volatile int *cv) {}
void twice(S *a, S *b, const char *c, const char *d, int (*f)(S*), int (*g)(S*), S::N *, S::N *) {}
int ga[3]; int gaa[2][3]; extern const int gc[2] = {1,2}; int *gp; const int *gcp; int *const gpc = 0; extern int *const egpc = 0; int &gr = *new int; void (*gf)(int); int S::*gmp; int (S::*gmf)(int) const; volatile int gv; decltype(nullptr) gn; bool gb; wchar_t gw; char16_t g16; char32_t g32; char8_t g8; long double gld; signed char gsc; unsigned long gul; __int64 gi64; 
template<class T> T tv = T(); template<class T> struct TS { static T s; T m(T); template<class U> U n(U, T) { return U(); } struct In { T i(T t) { return t; } }; }; template<class T> T TS<T>::s; template<class T> T TS<T>::m(T t) { return t; }
template struct TS<int>; template<class T> T ft(T t, TS<T> *) { return t; } template<class T> auto fa(T t) { return t; } template<class T> auto *fap(T *t) { return t; } template<class T> const auto &far(const T &t) { return t; } template<class T> decltype(auto) fda(T t) { return t; } auto fnt() { return 1; } template<class T> auto ftr(T t) -> T { return t; }
int calls() { int i = 0; TS<int>::In n; const int &q = far(i); return tv<int> + (int)tv<double> + ft(1, (TS<int>*)0) + fa(1) + *fap(&i) + q + fda(1) + fnt() + ftr(1) + TS<int>().n(1L, 2) + n.i(1) + TS<char>::s; }
inline int inl() { static int c; struct L { int f() { static int d; return ++d; } }; return ++c + L().f(); }
int ui() { static int c; { static int c; c++; } return inl() + ++c; }
extern "C" { int cv; void cf() {} static int scf() { return 1; } } namespace N1 { extern "C" int ncv = 1; namespace N2 { int v; void f() {} } inline namespace IN { void g() {} } }
int u2() { return scf(); }
void operator<<(S&, int) {} S operator""_x(unsigned long long) { return S(); } bool operator==(const S&, const S&) { return true; } int operator<=>(const S&, const S&) { return 0; } void operator,(S&, S&) {} S &operator+=(S &s, int) { return s; } S operator-(S s) { return s; } S &operator++(S &s) { return s; } S operator++(S &s, int) { return s; } S *operator->*(S &s, int) { return 0; }
void ne() noexcept {} void nep(void (*)() noexcept, void (*)()) {} struct NM { void m() noexcept {} void c() const noexcept {} }; void cnm() { NM().m(); NM().c(); }
typedef struct { int a; } TD; void td(TD*) {} struct { int q; } un1; enum { ea, eb } ev; void uf(decltype(ev)) {} union { int ua; float ub; } uv; typedef enum { x1 } TE; void te(TE) {}
int main(int, char **) { return use() + calls() + ui(); }

// MANGLE: ??$fa@H@@YA?A_PH@Z
// MANGLE: ??$fap@H@@YAPEA_PPEAH@Z
// MANGLE: ??$far@H@@YAAEB_PAEBH@Z
// MANGLE: ??$fda@H@@YA?A_TH@Z
// MANGLE: ??$ft@H@@YAHHPEAU?$TS@H@@@Z
// MANGLE: ??$ftr@H@@YAHH@Z
// MANGLE: ??$n@J@?$TS@H@@QEAAJJH@Z
// MANGLE: ??$tv@H@@3HA
// MANGLE: ??$tv@N@@3NA
// MANGLE: ??0S@@QEAA@AEBU0@@Z
// MANGLE: ??0S@@QEAA@HZZ
// MANGLE: ??0S@@QEAA@XZ
// MANGLE: ??1S@@QEAA@XZ
// MANGLE: ??2@YAPEAX_K@Z
// MANGLE: ??2S@@SAPEAX_K@Z
// MANGLE: ??3S@@SAXPEAX@Z
// MANGLE: ??4S@@QEAAAEAU0@AEBU0@@Z
// MANGLE: ??6@YAXAEAUS@@H@Z
// MANGLE: ??8@YA_NAEBUS@@0@Z
// MANGLE: ??AS@@QECAHH@Z
// MANGLE: ??BS@@QEAAPEBDXZ
// MANGLE: ??BS@@QEBAHXZ
// MANGLE: ??E@YA?AUS@@AEAU0@H@Z
// MANGLE: ??E@YAAEAUS@@AEAU0@@Z
// MANGLE: ??G@YA?AUS@@U0@@Z
// MANGLE: ??HS@@QEBA?AU0@AEBU0@@Z
// MANGLE: ??J@YAPEAUS@@AEAU0@H@Z
// MANGLE: ??Q@YAXAEAUS@@0@Z
// MANGLE: ??RS@@QEGBAHH@Z
// MANGLE: ??RS@@QEHAAHH@Z
// MANGLE: ??Y@YAAEAUS@@AEAU0@H@Z
// MANGLE: ??_US@@SAPEAX_K@Z
// MANGLE: ??_VS@@SAXPEAX@Z
// MANGLE: ??__K_x@@YA?AUS@@_K@Z
// MANGLE: ??__M@YAHAEBUS@@0@Z
// MANGLE: ?arrp@@YAXQEAHQEBHQEAY03HQEAHP6AXH@ZUS@@AEAU1@$$QEAU1@PEDH@Z
// MANGLE: ?c@?1??inl@@YAHXZ@4HA
// MANGLE: ?c@?1??ui@@YAHXZ@4HA
// MANGLE: ?c@?2??ui@@YAHXZ@4HA
// MANGLE: ?c@NM@@QEBAXXZ
// MANGLE: ?calls@@YAHXZ
// MANGLE: ?cnm@@YAXXZ
// MANGLE: ?d@?1??f@L@?1??inl@@YAHXZ@QEAAHXZ@4HA
// MANGLE: ?e@N@S@@QEAA?AW4E@12@W4312@@Z
// MANGLE: ?egpc@@3QEAHEA
// MANGLE: ?f@L@?1??inl@@YAHXZ@QEAAHXZ
// MANGLE: ?f@N2@N1@@YAXXZ
// MANGLE: ?fnt@@YA@XZ
// MANGLE: ?g16@@3_SA
// MANGLE: ?g32@@3_UA
// MANGLE: ?g8@@3_QA
// MANGLE: ?g@IN@N1@@YAXXZ
// MANGLE: ?ga@@3PAHA
// MANGLE: ?gaa@@3PAY02HA
// MANGLE: ?gb@@3_NA
// MANGLE: ?gc@@3QBHB
// MANGLE: ?gcp@@3PEBHEB
// MANGLE: ?gf@@3P6AXH@ZEA
// MANGLE: ?gi64@@3_JA
// MANGLE: ?gld@@3OA
// MANGLE: ?gmf@@3P8S@@EBAHH@ZEQ1@
// MANGLE: ?gmp@@3PEQS@@HEQ1@
// MANGLE: ?gn@@3$$TA
// MANGLE: ?gp@@3PEAHEA
// MANGLE: ?gr@@3AEAHEA
// MANGLE: ?gsc@@3CA
// MANGLE: ?gul@@3KA
// MANGLE: ?gv@@3HC
// MANGLE: ?gw@@3_WA
// MANGLE: ?i@In@?$TS@H@@QEAAHH@Z
// MANGLE: ?inl@@YAHXZ
// MANGLE: ?m@?$TS@H@@QEAAHH@Z
// MANGLE: ?m@NM@@QEAAXXZ
// MANGLE: ?n@N@S@@QEAAXXZ
// MANGLE: ?ne@@YAXXZ
// MANGLE: ?nep@@YAXP6AXX_EP6AXXZ@Z
// MANGLE: ?pr@S@@AEAAXXZ
// MANGLE: ?prv@S@@0HB
// MANGLE: ?ps@S@@CAXXZ
// MANGLE: ?pt@S@@IEAAXXZ
// MANGLE: ?ptv@S@@1HA
// MANGLE: ?s@?$TS@D@@2DA
// MANGLE: ?s@?$TS@H@@2HA
// MANGLE: ?scf@@YAHXZ
// MANGLE: ?sf@S@@SAXXZ
// MANGLE: ?st@S@@2HA
// MANGLE: ?td@@YAXPEAUTD@@@Z
// MANGLE: ?te@@YAXW4TE@@@Z
// MANGLE: ?twice@@YAXPEAUS@@0PEBD1P6AH0@Z2PEAUN@1@3@Z
// MANGLE: ?u2@@YAHXZ
// MANGLE: ?ui@@YAHXZ
// MANGLE: ?use@@YAHXZ
// MANGLE: ?v@N2@N1@@3HA
