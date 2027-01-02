/* What comes behind the loops of a copied function runs once: a call there is no hot one, whose callee may be twice
 * as large.
 *
 * Why: the inliner reads how often a block runs from loops as ranges of blocks, and after a round of copies the way
 * out of a loop was in front of its body, in that range: all behind two loops counted 1024 times.  sqlite3VdbeHalt
 * was 41 KB at -O3 for clang's 3, of five copies of sqlite3RollbackAll and all that it calls.
 * (The rare call, left in behind_it, is what the second round is made for.)
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O3
 * COUNT: behind: call.*middling: 1
 */
extern void one(int), two(int);
long total;
struct node {
    struct node *next, *up;
    int kind;
};
static void middling(int x)
{
    total ^= x * 5;
    one(x * 5);
    total ^= x * 9;
    one(x * 9);
    total ^= x * 13;
    one(x * 13);
    total ^= x * 17;
    one(x * 17);
    total ^= x * 21;
    one(x * 21);
    total ^= x * 25;
    one(x * 25);
    total ^= x * 29;
    one(x * 29);
    total ^= x * 33;
    one(x * 33);
    total ^= x * 37;
    one(x * 37);
    total ^= x * 41;
    one(x * 41);
    total ^= x * 45;
    one(x * 45);
    total ^= x * 49;
    one(x * 49);
}
static int wanted(struct node *n, int kind)
{
    while (n->up)
        n = n->up;
    return n->kind == kind;
}
static void rare(int x)
{
    one(x);
    two(x * 3);
    total ^= x * 5;
    one(x * 7);
}
static void behind_it(struct node *n, int k)
{
    if (__builtin_expect(k > 1000, 0))
        rare(k);
    if (n->kind)
        middling(k);
}
int behind(struct node *n, int kind, int count)
{
    int i, k;
    for (i = 0; i < count; i++) {
        for (k = 0; k < count; k++) {
            if (!n[k].up)
                continue;
            if (wanted(&n[k], i))
                goto found;
        }
    }
    one(2);
    return 0;
found:
    behind_it(&n[i], k);
    return 1;
}
void other(struct node *n) { rare(3), rare(4), middling(n->kind), middling(2); }
