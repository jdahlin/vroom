/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* (a name that is refused there) */
/* a template argument that points to a member of another class than its
   parameter says: "mc" and the offset between the two */
struct Pad { long p; };
struct Base { int n; int get(){return 1;} };
struct D : Pad, Base { int own; }; struct E : Base {}; struct F : D, E {};
template<int D::*P> void f(){} template<int F::*P> void g(){} template<int (D::*P)()> void h(){}
template<int (F::*P)()> void h2(){} template<int Base::*P> void b(){} template<class T, T> struct X{}; template<const int Base::*> void c(){}
constexpr int D::*p1 = (int D::*)&Base::n; constexpr int F::*p2 = (int E::*)&E::n; constexpr int F::*p3 = (int D::*)&D::n;
constexpr int (D::*p4)() = &D::get;constexpr int (F::*p5)() = (int (E::*)())&E::get; constexpr int F::*p6 = &F::own;
constexpr int Base::*p7 = static_cast<int Base::*>(&D::own);
constexpr const int Base::*p8 = static_cast<int Base::*>(&D::own);
template void f<p1>(); template void h<p4>();
template void g<p2>(); template void g<p3>();template void h2<p5>();template void h2<nullptr>(); template void g<p6>(); template void b<p7>(); template void c<p8>();
void q(X<int D::*, p1>){} 
template void b<&Base::n>(); 
int main() { q(X<int D::*, p1>()); return 0; }
