/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.fct.def.default] a defaulted default constructor that the
   implicit one's rules delete, used; clang's errors and notes (not yet
   its -Wdefaulted-function-deleted at the declaration) */
struct R { R() = default; int &r; };
R r;
struct C { C() = default; const int c; };
void g() { C c; }
struct P { P() = default; int x; };
const P p;
struct M { M() = default; M(M &&) = default; };
void copy() { M m; M n = m; }
