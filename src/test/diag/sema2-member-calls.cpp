/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.match.funcs], [over.match.viable], [over.match.best], [class.access]:
   calls of member functions and of overloaded functions that are
   ill-formed, with clang's messages and notes */
struct S {
    int x;
    int f(int);
    int f(long);
    int g() { return 0; }
    int h(int) { return 0; }
  private:
    int p() { return 1; }
};
int u1(const S &c) { return c.g(); }
int u2(S &s) { return s.f(1.0); }
int u3(S &s) { return s.h(); }
int u4(S &s) { return s.p(); }
int u5(S &s) { return s.nope(); }
int bad() { return this->x; }
void q() const;
int h1(int);
int v(int, int, ...);
struct T { int m(int); };
int a1(){return h1(1,2);}
int b1(){return v(1);}
int c1(T &s){return s.m(1,2);}
int d1(T &s){return s.m();}
int h2(int x);
int z();
int t(int, int);
int a2(){return h2(1,2);}
int b2(){return z(1);}
int c2(){return t(1);}
int d2(){return h2();}
int f3(int);
int f3(long);
int h3(int);
int a3(){return f3(1.0);}
int b3(){return h3();}
