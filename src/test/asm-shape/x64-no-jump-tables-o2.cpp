/* #2251: -fno-jump-tables in C++: a switch is comparisons, without an indirect jump or a table of values.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-jump-tables
 * NO-MATCH: calls: jmpq?\t\*
 * MATCH: calls: \tj[a-z]+\t
 * NO-MATCH: values: jmpq?\t\*
 * NO-MATCH: values: \(%rip\)
 */
extern "C" {
int a(), b(), c(), d(), e(), f(), g(), h();
int calls(int x)
{
    switch (x) {
    case 0: return a();
    case 1: return b();
    case 2: return c();
    case 3: return d();
    case 4: return e();
    case 5: return f();
    case 6: return g();
    case 7: return h();
    }
    return 0;
}
int values(int x)
{
    switch (x) {
    case 0: return 7;
    case 1: return 1900;
    case 2: return 3;
    case 3: return 77;
    case 4: return 12;
    case 5: return 9999;
    case 6: return 5;
    }
    return 0;
}
}
