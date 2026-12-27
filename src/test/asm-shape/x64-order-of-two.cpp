/* The order of two numbers is (x > y) - (x < y), from one compare (vir/pass/simplify/rules.cpp:
 * order_simplify; arch/x64/vir/instructions.cpp: compare_again_drop).
 *
 * Why: every sort's comparison function; the order of random numbers is what a branch predictor
 * cannot guess.  A compare made again with the same operands, or exchanged ones, only takes room.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * NO-MATCH: order: \tj[a-z]+
 * NO-MATCH: order: \tcmp[lq][^\n]*\n(.*\n)*\tcmp[lq]
 * MATCH: order: \tsubl
 * NO-MATCH: bounds: \tcmp[lq][^\n]*\n(.*\n)*\tcmp[lq]
 */
extern "C" int order(const int *a, const int *b)
{
    const int x = *a, y = *b;
    return x < y ? -1 : (x > y);
}
extern "C" int bounds(unsigned x, unsigned y)
{
    return (x < y) + 4 * (y < x);
}
