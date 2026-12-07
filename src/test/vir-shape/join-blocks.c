// join-blocks: a block whose only predecessor ends in a jump to it joins
// that predecessor (an inlined call leaves one).
// ROW: join-blocks
// CHECK-NOT: main: ^b1:
static void f(void) {}
int main(void)
{
    f();
    return 0;
}
