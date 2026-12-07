// simplify: i2p(p2i x) is x, and a load of a constant just stored reads the
// constant: the compare of the inlined callee folds and the abort goes.
// ROW: simplify
// AFTER: simplify-merged
// CHECK-NOT: bar: abort
void abort(void);
struct s {
    const char *p;
    int t;
};
void foo(struct s *p)
{
    if (p->t != 1)
        abort();
    p->t = 2;
}
void bar(void) { foo(&(struct s){"hi", 1}); }
