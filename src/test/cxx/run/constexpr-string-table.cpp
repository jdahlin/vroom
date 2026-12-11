/* pointers to string literals in constexpr and static tables: each element
   names its own literal, and a constexpr function's local array is read
   (the evaluator finds a literal and an array by their objects) */
struct Entry {
    const char *name;
    const char *alias;
    int value;
};

constexpr Entry table[] = {
    {"one", "uno", 1}, {"two", "dos", 2}, {"three", "tres", 3},
    {"four", "cuatro", 4}, {"five", "cinco", 5}};
const char *names[] = {"alpha", "beta", "gamma"};

constexpr int length(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

constexpr int sum()
{
    const char *local[] = {table[4].name, table[0].alias, "xy"};
    int n = 0;
    for (const char *s : local)
        n += length(s);
    return n;
}

/* the default member initializer's literals go with its objects, and a
   later literal takes one of their places */
struct Seeded {
    int seed = 0;
    int n = "a"[seed] + "b"[seed];
    const char *p;
};
extern constexpr Seeded seeded{.p = "c"};

static_assert(sum() == 9);
static_assert(length(table[3].alias) == 6);

int main()
{
    int n = 0;
    for (const Entry &e : table)
        n += length(e.name) * 100 + length(e.alias) * 10 + e.value;
    if (n != 1900 + 210 + 15)
        return 1;
    return names[0][0] != 'a' || names[2][1] != 'a' ||
           seeded.p[0] != 'c' || seeded.n != 'a' + 'b' || sum() != 9;
}
