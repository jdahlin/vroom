/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.struct.bind]/1: a structured binding of static storage duration
   copies the array a call returns, the call made once */
int calls;
int store[2] = {1, 2};
struct Pair { short a; long b; };
Pair pairs[2] = {{1, 2}, {3, 4}};
int grid[2][2] = {{1, 2}, {3, 4}};
auto f() -> int (&)[2] { calls++; return store; }
auto g() -> Pair (&)[2] { calls++; return pairs; }
auto h() -> int (&)[2][2] { calls++; return grid; }
auto [x, y] = f();
auto [c, d] = g();
auto [r, s] = h();
auto &[xr, yr] = f();

/* [basic.lookup.unqual]/10: a name in a befriended member's declarator is
   looked up in its class, then in the class granting friendship */
struct A {
    typedef int AT;
    int f1(AT);
    int f2(float);
    int f3(char (*)(AT, float));
};
struct B {
    typedef char AT;
    typedef float BT;
    typedef char CT;
    friend int A::f1(AT);
    friend int A::f2(BT);
    friend int A::f3(CT (*)(AT, BT));

  private:
    static const int secret = 5;
};
/* (a class granting friendship to a member of the class it is itself a
   member of, the name found in neither) */
typedef int Global;
struct Outer {
    int member(Global);
    struct Inner {
        typedef float IT;
        friend int Outer::member(Global);

      private:
        static const int secret = 6;
    };
};
int Outer::member(int i) { return Inner::secret + i; }
int A::f1(int i) { return B::secret + i; }
int A::f2(float) { return B::secret * 2; }
int A::f3(char (*)(int, float)) { return B::secret * 3; }

int main()
{
    static auto [p, q] = f();
    if (calls != 5)
        return 1;
    store[0] = 9;
    pairs[0].b = 7;
    grid[1][1] = 8;
    if (x != 1 || y != 2 || xr != 9 || yr != 2 || p != 1 || q != 2)
        return 2;
    if (c.b != 2 || d.a != 3 || r[0] != 1 || s[1] != 4)
        return 3;
    x = 5;
    if (store[0] != 9)
        return 4;
    A a;
    if (a.f1(1) != 6 || a.f2(1) != 10 || a.f3(nullptr) != 15)
        return 5;
    Outer o;
    if (o.member(1) != 7)
        return 6;
    return 0;
}
