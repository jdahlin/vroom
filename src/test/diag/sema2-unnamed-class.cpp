/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: an unnamed class in a message is clang's "(unnamed struct at
   FILE:LINE:COL)"; a typedef names it for linkage ([dcl.typedef]/9) */
struct { int a; } s;
int x = s.b;
typedef struct { int c; } T;
int y = T().d;
