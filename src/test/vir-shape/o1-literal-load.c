// -O1: a load from a local array that only a copy of a string literal writes is the byte of the
// literal; the loop over it (a branch, a counter that moves on one path) is peeled once and the
// indices are constants.  Why: Dhrystone's Func2 reads String1Loc[1] and String2Loc[2].
// ROW: unroll-branches
// TARGETS: x64
// LEVEL: -O1
// STAGE: simplify
// COUNT: eq: load.*: 0
int eq(void)
{
    char a[31], b[31];

    __builtin_strcpy(a, "DHRYSTONE PROGRAM, 1'ST STRING");
    __builtin_strcpy(b, "DHRYSTONE PROGRAM, 2'ND STRING");
    int i = 1;
    char c = 0;
    while (i <= 1) {
        if (a[i] == b[i + 1]) {
            c = 'A';
            i++;
        } else
            break;
    }
    return c;
}
