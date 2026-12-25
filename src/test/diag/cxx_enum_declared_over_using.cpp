//% flags -std=c++20
/* [namespace.udecl]/12, [basic.scope.declarative]/4: a using-declaration brought
   another scope's enumeration into this one; an enum-head of its name declares
   a different enumeration, which conflicts with the target of the
   using-declaration (an opaque one, a definition, in a namespace or beside
   another using-declaration); a declaration in the enumeration's own scope,
   through an inline namespace, is a redeclaration */
/* diag-differs: clang says "declaration conflicts with target of using declaration already in scope" */
namespace N {
enum E : int;
enum F : int;
}
using N::E;
enum E : int { a };
namespace M {
using N::F;
enum F : int;
}
namespace N {
enum E : int { x };
}
namespace O {
inline namespace w {
enum H : int;
}
enum H : int { z };
}
