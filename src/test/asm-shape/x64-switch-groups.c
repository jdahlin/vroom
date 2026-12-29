/* A switch whose cases are in groups far apart is a search over the groups, each a table or a few compares, not one
 * compare for each case (vir/pass/switch-tree.cpp).
 *
 * Why: one gap made a row of compares of all cases.  V8's JSObject::GetHeaderSize, a hundred instance types in four
 * groups, was 1,389 instructions, 59 with clang; a type of the last group was behind 300 compares.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0 -O1 -O2
 * COUNT: groups: \tjmpq\t\* = 2
 * COUNT: groups: \tcmpl\t = 0..6
 */
int f(int);
int groups(int x)
{
    switch (x) {
    case 1: return f(3);
    case 2: return f(9);
    case 3: return f(1);
    case 4: return f(12);
    case 5: return f(7);
    case 6: return f(5);
    case 7: return f(2);
    case 500: return f(30);
    case 9001: return f(8);
    case 9002: return f(4);
    case 9003: return f(6);
    case 9004: return f(11);
    case 9005: return f(10);
    case 9006: return f(14);
    case 9007: return f(13);
    default: return 0;
    }
}
