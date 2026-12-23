// -O1: a global stored twice in a row with only a store to another global between is stored once.
// Why: llvm-test-suite Dhrystone's BoolGlob, stored in Proc5 and again in Func2's inlined body.
// ROW: overwritten-stores
// LEVEL: -O1
// STAGE: overwritten-stores
// COUNT: f: store.4: 2
int a, b;
void f(int c)
{
    int next = 2;

    a = 0;
    b = 7;
    if (c) /* the late row's: one block only once this is a select */
        next = 1;
    a = next;
}
