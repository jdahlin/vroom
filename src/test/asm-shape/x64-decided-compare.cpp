/* Behind a branch on x, `x == 0` is a constant: it is passed on as one, and nothing sets a register
 * from the flags to be tested again (vir/pass/simplify: decided_compares_fold).
 *
 * Why: Skia's aaa_fill_path keeps isLeft and isRite so, and each edge ran a sete, a movzbl, a test
 * and a jump more than clang's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * NO-MATCH: passed: set[a-z]+
 */
extern "C" void left(bool, int);
extern "C" void right(int, bool);
extern "C" void passed(int x, int y)
{
    const bool none = x == 0;
    if (x)
        left(none, y);
    else
        right(y, none);
}
