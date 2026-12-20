/* sema2: a discarded volatile glvalue is read ([expr.context]/2), and a volatile object's reads
 * and stores are kept at -O2: `flag;`, `*p;` and a volatile local each load; a
 * volatile local nothing reads is still stored.
 *
 * Why: the lowering evaluated a discarded expression for its calls alone and marked no access
 * volatile, so these reads went away (T16's review and the PR's review).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _Z4pollv: mov[a-z]*\t\(%rax\)
 * MATCH: _Z4readPVi: mov[a-z]*\t\(%rdi\)
 * MATCH: _Z5localv: movl\t\$1, [0-9]*\(%rsp\)
 * MATCH: _Z5localv: mov[a-z]*\t[0-9]*\(%rsp\), %[er]ax
 * MATCH: _Z5writev: movl\t\$2, [-0-9]*\(%r[sb]p\)
 */
extern volatile int flag;
void poll() { flag; }
void read(volatile int *p) { *p; }
int local()
{
    volatile int v = 1;
    return v;
}
void write() { volatile int w = 2; }
