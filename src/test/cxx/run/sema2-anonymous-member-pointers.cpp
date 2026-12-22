/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* cxx-run-requires: os!=windows */
/* [expr.unary.op]/3, [class.union.anon]: a pointer to an anonymous union's
   member is to a member of the class the union is in, at its offset there;
   bit-fields of an anonymous struct over a scalar */
struct A {
    int k;
    union {
        int i;
        float f;
    };
    int t;
};
struct Private {
  private:
    union {
        int z;
        int w;
    };

  public:
    int pad = 5;
    void set() { z = 3; }
    static int Private::*member() { return &Private::w; }
};
struct Bits {
    union {
        struct {
            unsigned lo : 4, hi : 12;
        };
        unsigned short all;
    };
};
int read(int A::*p)
{
    A a{1, {.i = 77}, 2};
    return a.*p;
}
int main()
{
    if (read(&A::k) != 1 || read(&A::i) != 77 || read(&A::t) != 2)
        return 1;
    Private p;
    p.set();
    if (p.*Private::member() != 3)
        return 2;
    A a{};
    A *at = &a;
    int A::*mp = &A::i;
    at->*mp = 8;
    if (a.i != 8 || a.k || a.t)
        return 3;
    Bits b{};
    b.lo = 3;
    b.hi = 5;
    if (b.all != 0x53)
        return 4;
    return 0;
}
