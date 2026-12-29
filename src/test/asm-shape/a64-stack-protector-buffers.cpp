/* -fstack-protector guards the functions clang does: those with an array of eight characters or more, or alloca.
 *
 * Why: a canary was in each function with any object on its stack: 76,614 of V8's functions, 2,312 with clang.  The
 * object is asked about once the function is optimized: one that became values does not count, one inlined does.
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -fstack-protector
 * NO-MATCH: calls: __stack_chk_fail
 * MATCH: chars: __stack_chk_fail
 * NO-MATCH: few: __stack_chk_fail
 * NO-MATCH: numbers: __stack_chk_fail
 * MATCH: member: __stack_chk_fail
 * NO-MATCH: object: __stack_chk_fail
 * NO-MATCH: address: __stack_chk_fail
 * NO-MATCH: promoted: __stack_chk_fail
 * MATCH: moves: __stack_chk_fail
 * MATCH: inlined: __stack_chk_fail
 * NO-MATCH: never: __stack_chk_fail
 */
struct named {
    int n;
    char text[16];
};
struct pair {
    int a, b;
};
extern "C" {
void use(void *);
int sum(int, int);
int calls(int a, int b) { return sum(a, b) + 1; }
int chars(int i) { char b[64]; use(b); return b[i]; }
int few(int i) { char b[4]; use(b); return b[i]; }
int numbers(int i) { int b[64]; use(b); return b[i]; }
int member(int i) { struct named p; use(&p); return p.text[i]; }
int object(int i) { struct pair p = {i, i}; use(&p); return p.a; }
int address(int i) { int b = i; use(&b); return b; }
int promoted(int i) { int b[2]; b[0] = i; b[1] = 2; return b[0] + b[1]; }
int moves(int i) { char *b = (char *)__builtin_alloca(i); use(b); return b[i]; }
static inline int filled(int i) { char b[32]; use(b); return b[i]; }
int inlined(int i) { return filled(i) + 1; }
__attribute__((no_stack_protector)) int never(int i) { char b[64]; use(b); return b[i]; }
}
