//% flags -std=c++20
/* [dcl.type.elab]/2: an elaborated-type-specifier that resolves to a
   typedef-name is ill-formed, also one of an enumeration */
/* diag-differs: clang words it "type alias 'A' cannot be referenced with the 'enum' specifier" */
enum E { a };
using A = E;
typedef E B;
enum A x;
enum B y;
