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

// the left operand is a pointer, or a truth value
const char *moved(const char *p, int b) { return p + TWENTY_THOUSAND(b); }
#define ANDED(x) x && x && x && x && x && x && x && x && x && x
bool all(int a)
{
    return ANDED(ANDED(ANDED(ANDED(a)))) && ANDED(ANDED(ANDED(ANDED(a))));
}
int chosen(int a)
{
    if (ANDED(ANDED(ANDED(a))) && a > 1)
        return 1;
    return 0;
}

static char bytes[40000];
int main()
{
    printf("%d %d %d\n", sum(3), dependent(2), folded);
    printf("%d\n", (int)(moved(bytes, 1) - bytes));
    printf("%d %d %d %d\n", all(0), all(5), chosen(1), chosen(2));
    return 0;
}
