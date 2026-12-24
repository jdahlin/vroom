/* diag-vxx-flags: -std=c++20 */
// [class.access.base]/6: the object converts to the class a qualified name
// gives; an inaccessible base is an error, "bad" below, for a non-static
// member only.
namespace z{struct A{int f();int x; static int s(); static int t; void m(int); static void m(char); using T=int;};}
class P:z::A{int k(){return z::A::f()+P::A::x;} friend struct F;}; 
struct Q:P{int g(){return z::A::f();} // bad
 int h(){return ::z::A::x;} // bad
 int i(){return ::z::A::s()+::z::A::t;}
 void j(){::z::A::m('c');}
 void k2(){::z::A::m(1);} // bad
 int sz(){return sizeof(::z::A::x);} 
};
struct F{};
struct A1{int a;}; struct B1:protected A1{}; struct C1:B1{int g(){return A1::a+B1::a+B1::A1::a;}};
struct M:virtual A1{}; struct N:M,private virtual A1{int g(){return A1::a;}}; struct O:N{int g(){return ::A1::a;}};
struct G1{int q;}; struct H1:private G1{}; struct I1:H1{int g(){return H1::q;}}; // bad
struct H2:private G1{using G1::q;}; struct I2:H2{int g(){return H2::q+q;}int h(){return ::G1::q;}}; // h bad
template<class T> struct TB{int v;}; template<class T> struct TD:TB<T>{int g(){return TB<T>::v;}}; struct TE:private TD<int>{int g(){return TB<int>::v+TD<int>::v;}}; int use(){TE e;return e.g();}
// a member a using-declaration of the named class, or of its base, brings from
// a base inaccessible here
struct J1{int*b();const int*b()const;static int m();int m(int);int d;};
class J2:J1{public: using J1::b;using J1::m;using J1::d;}; struct J3:J2{};
struct J4:private J2{int*g(){return J2::b();} const int*h()const{return J2::b()+J2::m()+J2::d;} int i(){return J2::m(1);}};
struct J5:private J3{int*g(){return J3::b();} const int*h()const{return J3::b()+J3::m()+J3::d;} int i(){return J3::m(1)+J2::m(1)+::J2::m(1);}};
struct J6:J2{int i(){return ::J1::m()+::J1::m(::J1::m());}}; // bad
struct K1{static int m();int m(int);template<class T>int t(T);}; class K2:K1{public:using K1::m;using K1::t;};
int k(K2&a){return a.m(1)+a.K2::m(1)+a.m()+a.t(1);} struct K3:K2{int i(){return m(1)+this->m(1)+t(1)+K2::t(1);}};
