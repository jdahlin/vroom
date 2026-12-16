// -g: a block that only jumps on is threaded away, unless a scope ends in
// it: the record that ends x's value goes with it.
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
