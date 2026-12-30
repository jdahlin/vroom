// promote: a slot whose address does not escape (here a compound literal an
// inlined callee reads and writes through its pointer) becomes SSA values;
// the slot and its stores go.
// PASSES: -promote-simplified
// ROW: promote-again
// AFTER: promote-again
// CHECK-NOT: bar: slot \$
struct s { const char *p; int t; };
static void foo(struct s *p)
{
    if (p->t != 1)
        __builtin_abort();
    p->t = 2;
}
void bar(void) { foo(&(struct s){"hi", 1}); }
