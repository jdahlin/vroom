/* cxx-run-flags: -fsema2 */
// [expr.add]/1: a sum groups to the left, so it nests as deep as it is long;
// generated code (tables, checksums) writes chains of thousands of terms.
extern "C" int printf(const char *, ...);
#define TEN(x) x + x + x + x + x + x + x + x + x + x
#define HUNDRED(x) TEN(TEN(x))
#define THOUSAND(x) TEN(HUNDRED(x))
#define TWENTY_THOUSAND(x) TEN(THOUSAND(x)) + TEN(THOUSAND(x))

int sum(int a)
{
    return TWENTY_THOUSAND(a);
}
template <class T> T dependent(T a)
{
    return HUNDRED(a) - a * 50;
}
constexpr int folded = THOUSAND(1);

int main()
{
    printf("%d %d %d\n", sum(3), dependent(2), folded);
    return 0;
}
