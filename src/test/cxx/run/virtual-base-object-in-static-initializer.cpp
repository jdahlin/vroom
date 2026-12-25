/* [dcl.constexpr]/3.4: an object of a class with a virtual base, met where a static
   variable's initializer is tried as a constant, makes it dynamic (std::ifstream). */
struct ios { int x = 3; }; struct s : virtual ios { s(int n) : q(n) {} s(const s&o):ios(),q(o.q){} int q; };
int f1(){ static const int m = []{ s a(1); return a.x+a.q; }(); return m; }
int f2(){ static const int m = []{ return s(2).q; }(); return m; }
int f3(){ static const int m = []{ s*p = new s(3); int r=p->q; delete p; return r; }(); return m; }
int f4(){ static const int m = [](s v){ return v.q; }(s(4)); return m; }
s mk(int n){ return s(n); }
int f5(){ static const int m = []{ const s&r = mk(5); return r.q; }(); return m; }
int f6(){ static const int m = []{ s a[2]={6,7}; return a[0].q; }(); return m; }
int f7(){ static const int m = []{ auto l=[]{ return s(7); }; return l().q; }(); return m; }
int f8(){ static const int m = []{ s*p = new s[2]{8,9}; int r=p->q; delete[] p; return r; }(); return m; }
struct w { s in; w(int n):in(n){} }; int f9(){ static const int m = []{ w a(9); return a.in.q; }(); return m; }
struct ag { s in; int k; }; int f10(){ static const int m = []{ ag a{10,1}; return a.in.q; }(); return m; }
int main(){ return f1()!=4||f2()!=2||f3()!=3||f4()!=4||f5()!=5||f6()!=6||f7()!=7||f8()!=8||f9()!=9||f10()!=10; }
