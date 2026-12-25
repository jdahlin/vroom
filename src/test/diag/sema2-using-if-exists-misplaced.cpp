/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_using_declarator_attributes] it applies to using-declarators
   alone */
#define UIE __attribute__((using_if_exists))
namespace NS { typedef int x; }
using alias UIE = NS::x;
template <class> using ta UIE = NS::x;
void f() UIE;
int v UIE;
struct UIE C {};
enum UIE En { };
struct M { int m UIE; void g() UIE; [[clang::using_if_exists]] int n; };
using namespace NS UIE;
[[clang::using_if_exists]] int w;
typedef int T UIE;
UIE int z;
void p(int q UIE);
[[clang::using_if_exists]] using NS::x;
