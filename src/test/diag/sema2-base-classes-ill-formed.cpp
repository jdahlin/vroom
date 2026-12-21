/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.derived], [class.mi], [class.union], [class.member.lookup]: a
   base-clause's errors and an ambiguous member; clang's messages */
struct A { int a; };
struct Incomplete;
union U { int u; };
int not_a_class;
struct D1 : Incomplete {};
struct D2 : A, A {};
struct D3 : U {};
union D4 : A {};
struct D5 : not_a_class {};
struct L { int m; };
struct R { int m; };
struct Both : L, R {};
int ambiguous(Both b) { return b.m; }
