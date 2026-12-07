// dead-params: a block parameter nothing reads goes, with its operands
// (`x && touch()` whose value is never used: the join keeps no parameter).
// ROW: dead-params
// CHECK-NOT: f: ^b\d+\(
// CHECK: f: ret 17
int touch(int);
int f(int x)
{
    int dead = x && touch(3);
    (void)dead;
    return 17;
}
