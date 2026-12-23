// -O1: a global stored twice in a row with only a store to another global between is stored once.
// Why: llvm-test-suite Dhrystone's BoolGlob, stored in Proc5 and again in Func2's inlined body.
// ROW: overwritten-stores
// LEVEL: -O1
// STAGE: overwritten-stores
// COUNT: f: store.4: 2
int a, b;
void f(void)
{
    a = 0;
    b = 7;
    goto next; /* the late row's: the blocks are joined after the early one */
next:
    a = 1;
}
