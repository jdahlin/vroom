// A static variable that nothing writes is its initial value; one written in any way is not.
extern "C" int printf(const char *, ...);

namespace
{
int seven = 7;
double half = 0.5;
int assigned = 1, pointed = 1, referred = 1, captured = 1;
int computed = [] { return 5; }();
struct Counter {
    static inline int shared = 3;
    int value = 1;
} counter;
} // namespace
static int table[4] = {1, 2, 3, 4};
static int *second = &table[1];
static int argument_count = 0;
static void add(int &r)
{
    r++;
}

__attribute__((noinline)) static void write_all(int argc)
{
    assigned = argc + 1;
    int *p = &pointed;
    *p = 2;
    add(referred);
    [&] { captured = 2; }();
    counter.value = 2;
    Counter::shared++;
    table[1] = 9;
    argument_count = argc;
}

int main(int argc, char **)
{
    printf("%d %g %d %d %d %d %d %d\n", seven, half, assigned, pointed, referred, captured, computed, *second);
    write_all(argc);
    printf("%d %d %d %d %d %d %d %d\n", assigned, pointed, referred, captured, counter.value, Counter::shared, *second,
           argument_count);
}
