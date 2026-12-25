/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [class.inhctor.init]/1, [class.default.ctor]/2: the rest of the object */
struct G { G(int); };
struct H : G { using G::G; G g; };
H h(0);
struct R : G { using G::G; int &r; };
R r{0};
struct K : G { using G::G; const int k; };
bool made = __is_constructible(K, int);
K k(1);
struct Fine : G { using G::G; G g{2}; };
Fine fine(1);
/* [over.match.funcs]/8: B's constructor of a D is none of D's */
struct D;
struct B { B(int); B(const D &) = delete; };
struct D : B { using B::B; D(double); };
D d(1.0);
D copy{d};
