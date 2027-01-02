// -g: what is generated may not differ.  The inner scope ends in a block that only jumps on, which
// is jumped past as without -g, and the record that ends y's value is where the jump leads.
// ROW: none
// AFTER: canon
// LEVEL: -O1
// FLAGS: -g
// COUNT: f: b\d+:: 5
// CHECK: f: dbg \d+ = none
extern int sink, other;
void f(int n)
{
    if (n) {
        int y = n + 1;
        if (other)
            sink = y;
    }
    other = 0;
}
