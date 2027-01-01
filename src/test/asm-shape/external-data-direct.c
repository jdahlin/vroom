/* -fdirect-access-external-data: a position-independent program reads a variable of another file where it is, not through
 * the global offset table.  As clang: functions, thread-locals and weak variables are reached as before.
 *
 * Why: GCC does so by default, and CPython's files read each other's variables in most bytecodes: 1% of its instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0 -O1 -O2
 * FLAGS: -fPIE -fdirect-access-external-data
 * MATCH: reads: elsewhere\(%rip\)
 * NO-MATCH: reads: GOT
 * MATCH: reads_weak: maybe@GOTPCREL
 * MATCH: reads_thread: GOTTPOFF
 * MATCH: takes_function: function@GOTPCREL
 */
extern int elsewhere, maybe __attribute__((weak));
extern __thread int of_thread;
int function(void);

int reads(void) { return elsewhere; }
int *reads_weak(void) { return &maybe; }
int reads_thread(void) { return of_thread; }
int (*takes_function(void))(void) { return function; }
