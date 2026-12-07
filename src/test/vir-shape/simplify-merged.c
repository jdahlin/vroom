// simplify-merged: the constant the condition merge leaves is folded: the
// comparison of a folded conditional is gone, f returns 5.
// ROW: simplify-merged
// AFTER: simplify-merged
// CHECK: main: ret 0:i64
extern unsigned int bad;
static unsigned f(unsigned cmd)
{
    cmd = (cmd == (2U | (((sizeof(int) == sizeof(int[1]) && sizeof(int) < 16384)
                              ? sizeof(int)
                              : bad)
                         << 16)))
              ? 5
              : 6;
    return cmd;
}
int main(void) { return f(2U | (4u << 16)) != 5; }
