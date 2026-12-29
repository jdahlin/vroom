// trivial-again: after the second promotion (on VIR), a branch whose two ways
// now lead to one block, one of them through a block that held only a store
// promotion removed, is a jump: the stores to p->t are never read, so the
// branch on x == (i & 0x25) that guarded them goes (its test then is dead,
// for simplify-again).
// PASSES: -promote-simplified
// ROW: trivial-again
// AFTER: trivial-again
// CHECK: bar: icmp.ne
// CHECK-NEXT: bar: br b
struct s { int a, t; };
static int pick(struct s *p, int n, int x)
{
    for (int i = 0; i < n; i++)
        if (x == (i & 0x25))
            p->t = i;
    return p->a;
}
int bar(int n, int x) { return pick(&(struct s){42, 0}, n, x); }
