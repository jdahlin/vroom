/* diag-vxx-flags: -std=c++20 -fsema2 -ferror-limit=0 */
/* [dcl.meaning]/3.4: a qualified declarator-id of a variable (template) names
   a member declared before */
template <class> struct A {};
struct B {};
namespace N { template <class T> int here = 0; }
template <class T> int x = 0;
template <> template <class U> int A<int>::x<U &> = 4;
template <> template <class U> int A<int>::w = 4;
template <class T> template <class U> int A<T>::u = 4;
template <> int A<int>::r = 4;
template <class U> int B::q = 4;
template <class U> int N::gone = 4;
template <class U> int N::here<U *> = 4;
template <> int N::here<int> = 4;

/* [impl.clang]: the ';' ends a declaration whose initializer lacks its } */
struct Unclosed { int a { 0; int b = missing0; };
int unclosed { 0;
int after = missing1;

/* the enumerators of an enumeration whose underlying type is ill-formed */
enum E : unknown0 { e0 = missing2 };
enum : decltype(missing3) { e1 = missing4, e2 = 2 };
static_assert(e2 == 3);

/* a subscript of nothing, before C++23 */
void subscripts(int *p)
{
    p[] = missing5;
    missing6[];
}

/* no decl-specifiers and no function */
::~B {};
