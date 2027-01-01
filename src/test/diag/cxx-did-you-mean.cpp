/* [impl.clang] "did you mean": the closest visible name, of the kind that can stand there; none when two are as close, for a member of an object, and for a value that is called */
/* diag-vxx-flags: -std=c++20 -w -ferror-limit=0 */
int counter;
struct Widget { int width; void resize(); static int total; struct Inner {}; enum Color { Red, Green }; };
namespace shapes { struct Circle {}; int area; void function(); template <class T> struct Box {}; }
int a() { return conter; }
int b() { int length = 1; return lenght; }
Widgt c;
int d(Widget &w) { return w.width2; }
shapes::Cirle e;
int f() { return shapes::aera; }
int g() { return Widget::totl + Widget::Gren; }
Widget::Inne h;
enum class Mode { Fast, Slow };
Mode i = Mode::Fst;
void j() { shapes::functio(); }
using shapes::functoin;
using shapes::are;
using typename shapes::Aera;
struct Derived : Widget { int k() { return widh; } Derived *me() { return ths; } };
template <class Type> Typ l();
template <class T> struct Holder {};
Holde<int> m;
int conta, contb;
int n() { return contx; }
int o() { return countr(1); }
int p() { return Widgets; }
int *q() { return nullpt; }
doble r;
using namespace shapes;
void s() { functon(); }
#define BAD conter
int t() { return BAD; }
