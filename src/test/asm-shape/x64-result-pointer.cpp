/* The address of a result in memory is kept in the frame only when something overwrites the
 * register it came in.
 *
 * Why: every small function that returns a struct in memory had a frame, a store and a load for it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-OPERAND: leaf: %rsp
 * MATCH: leaf: movq	%rdi, %rax
 * MATCH: calls: movq	%rdi, [0-9]*\(%rsp\)
 * MATCH: calls: movq	[0-9]*\(%rsp\), %rax
 */
struct Big { long a[5]; };
long other(long);
extern "C" Big leaf(long x) { return {{x, x + 1, 2, 3, 4}}; }
extern "C" Big calls(long x) { return {{x, other(x), 2, 3, 4}}; }
