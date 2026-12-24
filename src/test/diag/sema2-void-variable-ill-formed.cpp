/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [basic.types]/8: a declaration that is no definition declares no variable of type void either */
struct M { static void v; static const void w; };
template <class T> struct D { static T t; static const T u; };
template struct D<void>;
extern void e;
extern "C" const void c;
void f() { extern void b; }
template <class T> struct P { static void v; };

/* an incomplete class may still be declared so */
struct Later;
extern Later later;
struct Holds { static Later one; static int many[]; };
