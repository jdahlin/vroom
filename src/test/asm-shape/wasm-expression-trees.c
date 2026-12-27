/* What is read once is computed where it is read (arch/wasm/vir/expression.cpp):
 * no local between the operations of an expression, addresses of wasm32 are
 * computed in 32 bits and a member's offset is the access's own.  A load does
 * not move past a store.
 *
 * TARGET: wasm32-unknown-emscripten
 * LEVEL: -O2
 * NO-TEXT: tree: local.set|local.tee|i64
 * TEXT: member: i32.load\t8:p2align=2
 * NO-TEXT: member: i64
 * NO-TEXT: element: i64
 * MATCH: swap: (.*\n)*?\ti32.load\t0:p2align=2\n\tlocal.set\t(.*\n)*?\ti32.load\t0:p2align=2\n(.*\n)*?\ti32.store
 */
struct s {
    int a, b, c;
};
int tree(int a, int b, int c)
{
    return (a + b) * (b - c) ^ (a & c);
}
int member(struct s *p)
{
    return p->c + 1;
}
int element(int *p, unsigned char i)
{
    return p[i];
}
void swap(int *a, int *b)
{
    int t = *a;
    *a = *b;
    *b = t;
}
