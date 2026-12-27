// Branches that only choose what a global is next are one xor once the loop keeps the global in a
// register: sink-loop-stores comes behind if-conversion, which runs again then (Misc/whetstone).
// ROW: if-conversion-sunk
// TARGETS: x64
// LEVEL: -O1
// STAGE: simplify-sunk
// COUNT: jumps: .* = xor .*: 1
// COUNT: jumps: .* = select .*: 0
int flag;
void jumps(long n)
{
    flag = 1;
    for (long i = 1; i <= n; i++) {
        if (flag == 1)
            flag = 2;
        else
            flag = 3;
        if (flag > 2)
            flag = 0;
        else
            flag = 1;
        if (flag < 1)
            flag = 1;
        else
            flag = 0;
    }
}
