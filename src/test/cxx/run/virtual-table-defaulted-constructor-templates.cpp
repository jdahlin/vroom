/* cxx-run-flags: -fexceptions */
/* as virtual-table-defaulted-constructor.cpp, the objects made in a template or generic lambda alone: by C, whose default
   constructor is defaulted and which declares another, itself and as a member of W, which declares none */
struct I { virtual int value() const = 0; };
template <int N> struct B : I { int value() const override { return N; } };
template <int N> struct C : B<N> { C() = default; C(int) {} };
int get(const I &i) { return i.value(); }
template <class T> int a2() { C<2> w; return get(w); }
template <class T> int a3() { return get(*new C<3>); }
template <class T> int a4() { return get(*new C<4>()); }
template <class T> int a5() { C<5> w[2]; return get(w[1]); }
template <class T> int a6() { C<6> w{}; return get(w); }
template <class T> int a7() { return get(C<7>()); }
template <class T> int a8() { return get(C<8>{}); }
template <class T> int a9() { static C<9> w; return get(w); }
template <class T> C<10> m10() { return {}; }
template <class T> int a11(bool b) { return get(b ? C<11>() : C<11>()); }
template <class T> int a12() { return [w = C<12>()] { return get(w); }(); }
template <class T> struct M { C<13> w; int k; M() : k(1) {} };
template <class T> struct M2 { C<14> w = C<14>(); M2() {} };
template <class T> int a15(const C<15> &w = C<15>()) { return get(w); }
template <int N> int a16() { C<N> w; return get(w); }
template <class T> struct M3 { C<18> w; M3() : w() {} };
template <class T> struct M4 : C<19> { M4() {} };
template <class T> struct M5 { C<20> w[2]; M5() : w() {} };
template <class T> int a21() { return get((new C<21>[2])[1]); }
template <class T> struct M6 { C<22> w{}; };
template <class T> int a23() { M6<T> m; return get(m.w); }
int a24(const C<24> &c = {}) { return get(c); }
template <class T> int a25() { try { throw C<25>(); } catch (C<25> &c) { return get(c); } }
struct Z { C<26> w; }; struct ZZ { Z z[2]; int i; };
template <class T> int a26() { ZZ z = {}; return get(z.z[1].w); }
template <class T> int a27() { ZZ z{{}, 1}; return get(z.z[1].w); }
namespace held
{
template <int N> struct W { C<N> d; };
template <class T> int a1() { W<1> w; return get(w.d); }
template <class T> int a2() { C<2> w; return get(w); }
template <class T> int a3() { return get((new W<3>)->d); }
template <class T> int a4() { return get((new W<4>())->d); }
template <class T> int a5() { W<5> w[2]; return get(w[1].d); }
template <class T> int a6() { W<6> w{}; return get(w.d); }
template <class T> int a7() { return get(W<7>().d); }
template <class T> int a8() { return get(W<8>{}.d); }
template <class T> int a9() { static W<9> w; return get(w.d); }
template <class T> W<10> m10() { return {}; }
template <class T> int a11(bool b) { return get((b ? W<11>() : W<11>()).d); }
template <class T> int a12() { return [w = W<12>()] { return get(w.d); }(); }
template <class T> struct M { W<13> w; int k; M() : k(1) {} };
template <class T> struct M2 { W<14> w = W<14>(); M2() {} };
template <class T> int a15(const W<15> &w = W<15>()) { return get(w.d); }
template <int N> int a16() { W<N> w; return get(w.d); }
template <class T> struct M3 { W<18> w; M3() : w() {} };
template <class T> struct M4 : W<19> { M4() {} };
struct D21 { W<21> w; D21() = default; D21(int) {} };
template <class T> int a21() { D21 d; return get(d.w.d); }
int run()
{
    bool ok = a1<int>() == 1 && a2<int>() == 2 && a3<int>() == 3 && a4<int>() == 4 && a5<int>() == 5 && a6<int>() == 6 &&
        a7<int>() == 7 && a8<int>() == 8 && a9<int>() == 9 && get(m10<int>().d) == 10 && a11<int>(true) == 11 && a12<int>() == 12 &&
        get(M<int>().w.d) == 13 && get(M2<int>().w.d) == 14 && a15<int>() == 15 && a16<16>() == 16 &&
        [](auto) { W<17> w; return get(w.d); }(0) == 17 && get(M3<int>().w.d) == 18 && get(M4<int>().d) == 19 && a21<int>() == 21;
    return !ok;
}
}
int main()
{
    bool ok = a2<int>() == 2 && a3<int>() == 3 && a4<int>() == 4 && a5<int>() == 5 && a6<int>() == 6 &&
        a7<int>() == 7 && a8<int>() == 8 && a9<int>() == 9 && get(m10<int>()) == 10 && a11<int>(true) == 11 && a12<int>() == 12 &&
        get(M<int>().w) == 13 && get(M2<int>().w) == 14 && a15<int>() == 15 && a16<16>() == 16 &&
        [](auto) { C<17> w; return get(w); }(0) == 17 && get(M3<int>().w) == 18 && get(M4<int>()) == 19 &&
        get(M5<int>().w[1]) == 20 && a21<int>() == 21 && a23<int>() == 23 - 1 && a24() == 24 && a25<int>() == 25 && a26<int>() == 26 && a27<int>() == 26;
    return !ok || held::run();
}
