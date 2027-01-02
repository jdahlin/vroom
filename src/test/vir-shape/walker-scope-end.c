// -g: a block that only jumps on is jumped past; a scope that ends in it ends where the jump leads:
// the record that ends x's value is carried there.
// ROW: none
// AFTER: canon
// LEVEL: -O1
// FLAGS: -g
// CHECK: f: dbg \d+ = none
extern volatile int sink;
void f(int n)
{
    for (int i = 0; i < n; i++) {
        int x = i + sink;
        if (x & 1)
            sink = 1;
        else
            sink = 2;
    }
}
