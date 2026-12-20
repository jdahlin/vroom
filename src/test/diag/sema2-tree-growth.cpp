/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 analyses each declaration as the parser finishes it, while the
   syntax tree goes on growing: 1024 redeclarations move the tree's arrays
   several times, and the errors at the end must still read the nodes
   and the lines of the first declarations */
int f();
#define F4 int f(); int f(); int f(); int f();
#define F16 F4 F4 F4 F4
#define F64 F16 F16 F16 F16
#define F256 F64 F64 F64 F64
F256 F256 F256 F256
int f() { return 0; }
int f() { return 1; } /* [basic.def.odr]/1 */
int f;                /* [basic.scope.declarative]/4 */
