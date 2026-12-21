/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 [expr.const], [stmt]: the statements and modifications of a
   constexpr function, each value computed at compile time (static_assert)
   and again at run time.  The exit status is the number of wrong values */
constexpr int branches(int n)
{
    if (n < 0)
        return -1;
    else if (n == 0) {
        return 0;
    }
    if (int twice = n + n; twice > 4)
        return 2;
    return 1;
}
constexpr int loops(int n)
{
    int sum = 0;
    for (int i = 0; i < n; ++i) {
        int square = i * i;
        if (i == 2)
            continue;
        if (i == 7)
            break;
        sum += square;
    }
    int k = 0;
    while (k < 3)
        k++;
    do {
        --k;
        sum = sum + 100;
    } while (k > 0);
    return sum;
}
constexpr int picks(int n)
{
    int r = 0;
    switch (n) {
    case 0:
        r = 10;
        break;
    case 1:
    case 2:
        r = 20;
    case 3:
        r += 1;
        break;
    default:
        r = 99;
    }
    return r;
}
constexpr int modifies(int n)
{
    int i = n;
    int old = i++;
    int next = ++i;
    i -= 1;
    i *= 3;
    i = i + 1;
    (i = i + 1) += 2;
    int a, b;
    a = b = i++;
    n += a - b;
    n > 0 ? ++old : ++next;
    return old * 10000 + next * 1000 + i * 10 + n;
}
constexpr int nested(int n)
{
    int total = 0;
    for (int i = 0; i < n; i++) {
        switch (i % 3) {
        case 0:
            continue;
        case 1:
            total += loops(i);
            break;
        default:
            total++;
        }
    }
    return total;
}
constexpr int long_loop()
{
    int x = 0;
    for (int i = 0; i < 100000; i++)
        x = (x + i) % 1000;
    return x;
}
static_assert(branches(-3) == -1 && branches(0) == 0 && branches(1) == 1 &&
              branches(9) == 2);
constexpr int looped = loops(20);
constexpr int picked = picks(0) * 1000000 + picks(1) * 10000 +
                       picks(3) * 100 + picks(7);
constexpr int modified = modifies(5);
constexpr int nest = nested(9);
constexpr int longest = long_loop();
int main()
{
    int one = 1;
    return (loops(20 * one) != looped) +
           (picks(0 * one) * 1000000 + picks(one) * 10000 +
                picks(3 * one) * 100 + picks(7 * one) !=
            picked) +
           (modifies(5 * one) != modified) + (nested(9 * one) != nest) +
           (long_loop() != longest) + (branches(9 * one) != 2);
}
