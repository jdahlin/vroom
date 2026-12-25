/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.static], [class.mfct]: static members and members defined out of
   their class, ill-formed; clang's messages */
struct Incomplete;
int Incomplete::f() { return 0; }          /* incomplete in the qualifier */
struct S {
    static int a = 1;                      /* [class.static.data]/4 */
    static const double d = 1.0;           /* needs constexpr */
    static int f() const;                  /* [class.static.mfct]/2 */
    static int b;
    static int b;                          /* declared twice */
    int g();
};
static int S::g() { return 0; }            /* static out of the class */
int S::h() { return 0; }                   /* no such member */
int use() { return S::g(); }               /* non-static, qualified */
