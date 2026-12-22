/* diag-vxx-flags: -std=c++20 -fsema2 */
/* PR #1516's review: an alias template's constraint, a redeclaration's
   requires-clause, two default member initializers of a union, noreturn
   after the first declaration, an enumeration's compound assignment, and
   an attribute's name, which declares nothing */
template <class T>
    requires false
using Al = T;
Al<int> x;
template <class T> struct S;
template <class T>
    requires false
struct S { int i; };
union Two {
    int a = 1;
    int b = 2;
};
void f();
[[noreturn]] void f();
enum E { e };
void g(E &v) { v |= e; }
typedef int __attribute__((matrix_type(2, 2))) v4;
int h() { return matrix_type; }
