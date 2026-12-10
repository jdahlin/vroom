/* [class.member.lookup]/6: a member operator delete found in base
   subobjects of different types is ambiguous */
/* diag-differs: clang words it "found in multiple base classes of different types", with notes */
struct X6 { static void operator delete(void*, int); };
struct X7 { static void operator delete(void*, int); };
struct X8 : X6, X7 { };
void f(X8 *x8) { delete x8; }
