// [dcl.enum]/4: a qualified enum-head-name shall refer to an enumeration
// previously declared directly in the class or namespace the
// nested-name-specifier refers to, or in an element of its inline
// namespace set (neither inherited nor introduced by a using-declaration),
// and the declaration shall appear in a namespace enclosing the previous
// declaration.
namespace A {
enum E : int;
enum InC : int;
enum InB : int;
enum class S : short;
inline namespace I {
enum F : int;
}
namespace C {
enum A::InC : int {}; // expected-error {{cannot define or redeclare 'InC' here because namespace 'C' does not enclose namespace 'A'}}
}
} // namespace A
enum A::E : int { e };
enum class A::S : short { s };
enum A::F : int { f }; // an element of A's inline namespace set
int use_e = A::e;
A::S use_s = A::S::s;
int use_f = A::f;

struct K {
    enum M : int;
};
struct Outer {
    enum M : int;
    struct T {
        enum Outer::M : int {}; // expected-error {{non-friend class member 'M' cannot have a qualified name}}
    };
};
enum K::M : int { m };
int use_m = K::m;

namespace B {
enum A::InB : int {}; // expected-error {{cannot define or redeclare 'InB' here because namespace 'B' does not enclose namespace 'A'}}
}
namespace G {
enum E : int;
}
namespace U {
using G::E;
}
enum U::E : int {}; // introduced by a using-declaration: clang accepts

struct Base {
    enum N : int;
};
struct Derived : Base {};
enum Derived::N : int {}; // expected-error {{no enum named 'N' in 'Derived'}}

namespace Empty {}
enum Empty::X : int {}; // expected-error {{no enum named 'X' in namespace 'Empty'}}

void in_function()
{
    enum K::M : int; // expected-error {{definition or redeclaration of 'M' not allowed inside a function}}
}
