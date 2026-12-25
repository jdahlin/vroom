/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions -w */
/* cxx-run-requires: os!=windows */
/* [class.dtor]/15: the destructor of a class template's specialization is
   defined wherever an object of it is destroyed: temporaries by conversion
   and by initializer list, conditions, default arguments, returned and
   thrown objects, array elements, aggregates' members, lambda captures and
   new-expressions (a missing definition fails the link) */
namespace std {
template <class T> class initializer_list {
    const T *first;
    __SIZE_TYPE__ count;
public:
    initializer_list() : first(nullptr), count(0) {}
    const T *begin() const { return first; }
    const T *end() const { return first + count; }
};
}
int made, destroyed;
template <int N> struct C {
  int v = N;
  C() { made++; }
  C(int x) : v(x) { made++; }
  C(int, int) { made++; }
  C(std::initializer_list<int>) { made++; }
  C(const C &o) : v(o.v) { made++; }
  C &operator=(const C &) = default;
  ~C() { destroyed++; }
};
void list_param(const C<1> &) {}
void conv_param(const C<2> &) {}
C<3> conv_return() { return 1; }
C<4> list_return() { return {1, 2}; }
void list_elems() { std::initializer_list<C<5>> l = {1, 2}; }
void conv_value(C<6>) {}
struct From7 { operator C<7>() const { return C<7>(); } };
void conv_fn(const C<7> &) {}
void cond(bool b) { b ? C<8>(1) : C<8>(2); }
void thrown() { try { throw C<9>(1); } catch (const C<9> &c) { (void)c.v; } }
void braced_cast() { (void)C<10>{1, 2}; }
void refbind() { const C<11> &r = 5; }
void arr() { C<12> a[2] = {1, 2}; }
void newed() { delete new C<13>{1, 2, 3}; }
struct Agg14 { C<14> m; C<15> n[2]; };
void agg() { Agg14 a{1, {2, 3}}; }
void assign() { C<16> q; q = {1, 2}; }
void newarr() { delete[] new C<17>[2]{1, 2}; }
struct M { C<18> m; M() : m{1, 2, 3} {} };
void member() { M m; }
void comma() { C<19>(1).v; }
void lam() { auto f = [c = C<20>{1, 2, 3}] { return c.v; }; f(); }
void default_argument(const C<21> &c = 4) {}
void default_list(const C<22> &c = {1, 2, 3}) {}
void default_value(C<23> c = C<23>()) {}
struct Agg24 { C<24> m; };
void agg_param(Agg24) {}
void agg_temp() { agg_param({1}); }
struct Agg25 { C<25> m; };
Agg25 agg_return() { return {{1, 2, 3}}; }
void condition() { if (C<26> c = 3; c.v) {} switch (C<27>(1).v) { default: break; } }
void loops() { for (int i = 0; i < C<28>(2).v; i++) {} }
void range() { for (const C<29> &c : {1, 2}) { (void)c; } }
void range_value() { int a[2] = {1, 2}; for (C<30> c : a) {} }
struct D { C<31> m{1, 2, 3}; C<32> n = 4; C<33> o = {1, 2}; };
void dmi() { D d; }
struct E { C<34> m{1}; E() {} };
void dmi2() { E e; }
void paren_new() { delete new C<35>(C<35>(1)); }
void sized(int n) { delete[] new C<36>[n]{}; }
struct B37 : C<37> { B37() : C<37>{1, 2, 3} {} };
void base() { B37 b; }
struct Holder { Holder(C<38>) {} };
void conversion_of_argument() { Holder h(5); }
void logical() { (void)(C<39>(1).v && C<39>(0).v); }
struct Op { friend int operator+(const C<40> &a, Op) { return a.v; } };
void op() { (void)(C<40>(1) + Op()); }
void member_of_temporary() { int x = C<41>{1, 2, 3}.v; }
struct Ref { const C<42> &r; };
void refmember() { Ref r{5}; }
void initlist_of_lists() { std::initializer_list<C<43>> l{{1, 2}, {3}, {}}; }
template <class T> void dependent() { T t = {1, 2}; take_dependent: (void)T(3); (void)T{4, 5, 6}; }
void deps() { dependent<C<44>>(); }
template <int N> C<N> generic(int x) { return x; }
void gen() { generic<45>(1); }
void explicit_cast() { (void)static_cast<C<46>>(1); (void)(C<47>)2; }
int main() {
  list_param({1, 2, 3}); conv_param(1); conv_return(); list_return(); list_elems();
  conv_value(3); conv_fn(From7()); cond(true); thrown(); braced_cast(); refbind(); arr();
  newed(); agg(); assign(); newarr(); member(); comma(); lam(); default_argument(); default_list();
  default_value(); agg_temp(); agg_return(); condition(); loops(); range(); range_value(); dmi(); dmi2();
  paren_new(); sized(2); base(); conversion_of_argument(); logical(); op(); member_of_temporary();
  refmember(); initlist_of_lists(); deps(); gen(); explicit_cast();
  __builtin_printf("%d %d\n", made, destroyed);
  return 0;
}
