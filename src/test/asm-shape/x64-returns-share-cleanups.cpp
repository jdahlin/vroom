/* The ways out of a scope to one place destroy its objects on one path (sema2/lower/statements.cpp,
 * leave_by_gotos), not each on its own.
 *
 * Why: V8 returns early under handle scopes and locks; runtime-object had 1.37 times clang's
 * instructions, 1.20 with this.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -std=c++20 -fno-exceptions
 * COUNT: returns: _ZN1SD[12]Ev: 1
 * COUNT: leaves: _ZN1SD[12]Ev: 3
 */
struct S { S(); ~S(); };
bool q();
int a(), b();
extern "C" int returns(int n)
{
    S s;
    if (n == 1)
        return a();
    if (n == 2)
        return 5;
    return b();
}
/* one for the continues, one for the breaks, one for the end */
extern "C" void leaves(int n)
{
    for (int i = 0; i < n; i++) {
        S s;
        if (q())
            continue;
        if (q())
            break;
        if (a())
            continue;
        if (b())
            break;
        a();
    }
}
