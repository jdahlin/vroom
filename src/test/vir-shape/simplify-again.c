// simplify-again: the second promotion (trivial-again.c) leaves a test nobody
// reads and the extension of a constant; simplifying again removes the one and
// folds the other.
// PASSES: -promote-simplified
// ROW: simplify-again
// AFTER: simplify-again
// CHECK-NOT: bar: icmp.ne
// CHECK: bar: ret 42:i64
struct s { int a, t; };
static int pick(struct s *p, int n, int x)
{
    for (int i = 0; i < n; i++)
        if (x == (i & 0x25))
            p->t = i;
    return p->a;
}
int bar(int n, int x) { return pick(&(struct s){42, 0}, n, x); }
