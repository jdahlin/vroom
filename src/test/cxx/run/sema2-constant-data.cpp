/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: the static data lowering folds constants to: a conversion outside
   an enumeration's range (no constant expression, but the value the code
   computes), a comma operator, a skipped division by zero, a chain of const
   variables and a block's static */
enum E { x, y };
E e = static_cast<E>(10);
constexpr int a = 2;
const int b = a * 3;
int s = b + a;
int comma = ((void)0, 2);
bool skipped = false && (1 / 0);
const int n0 = 1;
const int n1 = n0 + n0;
const int n2 = n1 + n1;
const int n3 = n2 + n2;
const int n4 = n3 + n3;
const int n5 = n4 + n4;
const int n6 = n5 + n5;
const int n7 = n6 + n6;
int chained = n7 + n7;
int h()
{
    static int v = b * b;
    return v + s;
}
int main()
{
    return (static_cast<int>(e) != 10) + (s != 8) + (comma != 2) + skipped +
           (chained != 256) + (h() != 44);
}
