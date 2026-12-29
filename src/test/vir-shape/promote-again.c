// promote-again: a compound literal whose address an inlined callee takes
// reaches promotion as i2p(p2i $slot) first; once simplify folds that, the
// second promotion removes the slot.
// PASSES: -promote-simplified
// ROW: promote-again
// AFTER: promote-again
// CHECK-NOT: bar: slot \$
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
