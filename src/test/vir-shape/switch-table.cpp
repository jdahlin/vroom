// A switch of four or more labels is one VIR switch, so the target's lowering
// picks a jump table, a bit set or a search; the direct builder emitted a
// chain of compares (an interpreter's dispatch loop became linear, and 4000
// labels cost a block each).  Consecutive labels share one block.
// ROW: none
// TARGETS: x64 a64
// FLAGS: -fvir-cxx=only
// CHECK: _Z1fi: switch
// CHECK-NOT: _Z1fi: icmp.eq
int f(int x)
{
    switch (x) {
    case 1:
    case 2:
        return 10;
    case 3:
        return 20;
    case 40:
        return 30;
    case 100:
        return 40;
    }
    return 0;
}
