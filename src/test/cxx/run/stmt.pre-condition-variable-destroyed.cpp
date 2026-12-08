/* [stmt.pre]/5, [stmt.while]/2: a variable a condition declares is destroyed
   with the statement, each iteration of a loop */
extern "C" int printf(const char *, ...);

static int made;
struct Guard {
    int v, id;
    Guard(int v) : v(v), id(++made) { printf("make %d %d\n", id, v); }
    ~Guard() { printf("drop %d %d\n", id, v); }
    operator int() const { return v; }
};

static int branch(int n)
{
    if (Guard g = n) {
        if (n > 5)
            return g.v;
        printf("then\n");
    } else {
        printf("else\n");
    }
    return 0;
}

static void loops()
{
    for (int i = 3; Guard g = i; i--) {
        if (i == 2)
            continue;
        printf("for %d\n", g.v);
    }
    int n = 3;
    while (Guard g = n--) {
        if (g.v == 1)
            break;
        if (g.v == 3)
            continue;
        printf("while %d\n", g.v);
    }
}

static int selected(int n)
{
    switch (Guard g = n) {
    case 1:
        printf("one %d\n", g.v);
        break;
    case 2:
        return 20;
    default:
        printf("other\n");
    }
    switch (int k = n + 1) {
    case 2:
        return k;
    }
    return 0;
}

int main()
{
    int total = branch(0) + branch(1) + branch(7);
    loops();
    total += selected(1) + selected(2) + selected(3);
    printf("%d %d\n", total, made);
    return 0;
}
