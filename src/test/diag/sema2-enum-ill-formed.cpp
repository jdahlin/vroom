/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* sema2: enumerations the standard forbids ([dcl.enum], [dcl.type.elab],
   [enum.udecl], [basic.lookup.qual]), each on clang's line with clang's
   words */
enum class Scoped { s32 = 32 };
enum U1 { u1 = Scoped::s32 };
enum class F2 : int { f = 1.5 };
enum F3 : char { f3 = 300 };
enum E : unsigned char { e1 = 255, e2 };
enum class Q2 : short;
enum Q2 : short;
enum R : int;
enum R : short;
enum B : float { b };
enum G { g1 };
G g = 1;
int k = Scoped::x;
namespace N { int y; }
int k3 = N::z;
enum N::Y *p;
enum Missing *m;
typedef int T;
void elaborated(enum T);
enum class Fruit { orange, apple };
enum class Colour { red, orange };
void f()
{
    using enum Fruit;
    using enum Colour;
}
enum Opaque : int;
using enum Opaque;
using enum T;
/* a scoped definition that fails halfway leaves its scope: h1 and h3 are
   the global namespace's, no redefinition */
enum class Half { h1, h2 = 1.5, h3 };
int h1 = 0;
int h3 = h1;

/* [enum.udecl]/1: a template's own enumeration is a dependent type */
template <class T> struct NamesItsOwn {
    enum class Own { own_a };
    using enum Own;
};
template <class T> void names_its_local()
{
    enum class Local { local_a };
    using enum Local;
}

/* an enumerator's value that only the instantiation finds invalid */
template <class T> struct DependentBase {
    enum E : T { too_large = 300 };
};
DependentBase<unsigned char> dependent_base;
