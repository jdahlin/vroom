/* sema2: a discarded-value expression keeps the calls inside it ([expr.context]/2): `*next();`
 * and `&*next();` call next.
 *
 * Why: the lowering evaluated a discarded expression only when it was itself a call, so a
 * call under * or & was dropped (found by T16's review).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _Z11indirectionv: (call|jmp).*_Z4nextv
 * MATCH: _Z7addressv: (call|jmp).*_Z4nextv
 */
int *next();
void indirection() { *next(); }
void address() { &*next(); }
