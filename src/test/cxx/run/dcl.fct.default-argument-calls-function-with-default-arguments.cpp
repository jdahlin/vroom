/* [dcl.fct.default]/5, [temp.inst]/12: a default argument that calls a
   function with default arguments of its own, Pass(Options o = Options()):
   the call that uses Pass's default argument uses Options's too, so
   Fn<int>'s constructor from nullptr (a class template's member) is
   needed (LLVM's RegAllocGreedyPass.h: Options(RegAllocFilterFunc F =
   nullptr), RAGreedyPass(Options Opts = Options()), a std::function) */
extern "C" int printf(const char *, ...);
typedef decltype(nullptr) nullptr_t;

template <typename T> struct Fn {
    T *p;
    int made;
    Fn(nullptr_t) : p(nullptr), made(1) {}
    Fn(const Fn &o) : p(o.p), made(o.made + 10) {}
    ~Fn() { printf("~Fn %d\n", made); }
};

template <typename T> struct Name {
    const char *text;
    Name(const char *t = "all") : text(t) {}
};

struct Options {
    Fn<int> F;
    Name<char> N;
    Options(Fn<int> F = nullptr, Name<char> N = Name<char>()) : F(F), N(N) {}
};

struct Pass {
    Pass(Options O = Options()) : O(O) {}
    Options O;
};

int main()
{
    {
        Pass p;
        printf("%d %d %s\n", p.O.F.p == nullptr, p.O.F.made, p.O.N.text);
    }
    return 0;
}
