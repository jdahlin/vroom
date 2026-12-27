/* [class.member.lookup]/6 with [dcl.type.simple]/1: a qualified type name
   whose lookup in a class finds different typedef-names in two bases is
   ambiguous; the same one through two paths is not */
struct A { using T = int; };
struct B { using T = long; };
struct C : A, B {};
C::T x;
struct S { using T = int; };
struct P : S {};
struct Q : S {};
struct R : P, Q {};
R::T y;
