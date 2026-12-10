/* [class.member.lookup]: an elaborated-type-specifier's lookup, which
   ignores non-type names, finds different classes in two bases */
/* diag-differs: clang words it "member 'a' found in multiple base classes of different types" */
struct A { int a; struct a {}; };
struct B { int a; struct a {}; };
struct E : A, B { struct a b; };
struct F { int a; };
struct G { struct a {}; };
struct H : F, G { struct a b; };
