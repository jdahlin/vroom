/* A struct is copied without vector registers where there are none, and in aligned parts where asked.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mgeneral-regs-only
 * NO-MATCH: copy: \tq\d|\td\d
 * MATCH: copy: \tldr\tx16
 */
typedef struct {
    long a[8];
} Eight;

void copy(Eight *a, const Eight *b)
{
    *a = *b;
}
