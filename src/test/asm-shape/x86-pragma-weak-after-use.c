/* #pragma weak after a use: the reference stays strong, but what is then
 * defined is weak, and is not folded into its callers.
 *
 * Why: the definition was strong, so a library's own definition of the
 * function was a duplicate symbol.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: defined: \.weak\tdefined
 * TEXT: after: \tjmp\tdefined
 */
int defined(void);
int absent(void);
int before(void) { return defined() + absent(); }
#pragma weak defined
#pragma weak absent
int defined(void) { return 1; }
int after(void) { return defined(); }
