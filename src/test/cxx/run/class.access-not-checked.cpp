/* cxx-run-flags: -std=c++20 -fno-access-control */
// [class.access]: not applied.
class A{ int x; static int s; struct I{int q;}; protected: void f(){} }; class B: A{}; int A::s=3;
int main(){ A a; a.x=1; a.f(); B b; A &r=b; A::I i{4}; return b.x*0+A::s+i.q-7+r.x*0; }
