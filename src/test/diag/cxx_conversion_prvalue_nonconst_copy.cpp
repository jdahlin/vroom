/* [dcl.init]/17.6.3 before C++17: the prvalue a conversion function
   yields is copied, and C(C&) binds no prvalue (CWG 177) */
/* diag-differs: clang words it "no viable constructor copying variable of type 'D'" */
/* diag-flags: -std=c++98 */
struct C { C(C&); };
struct D : C {};
struct E { operator D(); operator D&(); };
struct F { operator D(); };
F f;
C c = f;
