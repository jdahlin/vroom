/* diag-vxx-flags: -std=c++20  -fexceptions -fsyntax-only */
/* sema2: [dcl.constexpr]/6 a constexpr function without a return statement */
constexpr int f1(){}
constexpr int f2(bool b){ if(b) return 1; else return 2; }
constexpr int f3(){ throw 1; }
template<class T> constexpr T f4(){}
void g(){ auto l=[]()constexpr->int{}; auto m=[]()->int{}; }
consteval int f5(){}
struct S{constexpr int f(){} constexpr S(){} constexpr ~S(){} };
constexpr int f6(){ for(;;); }
constexpr void f7(){}
constexpr auto f8(){}
/* a class template's own class is a dependent type ([temp.dep.type]/9) */
template<class T> struct R{ constexpr R f(){throw 1;} constexpr R*p(){throw 1;}
  constexpr R&r(){throw 1;} constexpr T t(){throw 1;} constexpr int i(){throw 1;} };
void h(R<int> a){ a.f(); a.p(); a.r(); a.t(); a.i(); }
