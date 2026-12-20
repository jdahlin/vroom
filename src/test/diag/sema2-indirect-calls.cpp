/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [expr.call]/1 calls through a function pointer that agree with
   no parameter count ([over.match.viable]/2), and a callee that is no
   function or function pointer, as clang diagnoses them */
int add(int a, int b);
int v(int, ...);
int (*p)(int, int) = add;
int (*pv)(int, ...) = v;
int i;
int t1() { return p(1); }
int t2() { return p(1, 2, 3); }
int t3() { return pv(); }
int t4() { return i(1); }
