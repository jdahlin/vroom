// a static array holding pointers to data members, initialized dynamically:
// before its initializer runs the members are null (-1), not zero bits
struct O {
    int a, b;
};
struct Row {
    const char *name;
    int value;
    int O::*option;
    int O::*pair[2];
};

extern Row table[3];

/* an array of them at an odd offset, value-initialized */
struct __attribute__((packed)) Packed {
    char c;
    int O::*p[2];
    Packed() : c(1), p() {}
};

int seen()
{
    return !table[1].option && !table[2].pair[1] &&
           !table[0].name;
}
int before = seen(); /* runs before table's initializer */

volatile int five = 5;
Row table[3] = {{"x", five, &O::a, {&O::b, &O::a}},
                {"y", five},
                {"z", five, &O::b, {&O::a, &O::b}}};

int main()
{
    O o{7, 9};
    Packed packed;
    if (packed.c != 1 || packed.p[0] || packed.p[1])
        return 5;
    if (!before)
        return 1;
    if (o.*table[0].option != 7 || o.*table[0].pair[0] != 9)
        return 2;
    if (table[1].option)
        return 3;
    if (o.*table[2].option != 9 || o.*table[2].pair[0] != 7 || table[1].value != 5)
        return 4;
    return 0;
}
