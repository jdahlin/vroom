// A switch whose condition is a constant: clang's code generation does not
// evaluate it ([stmt.switch]/2, [impl.clang]), so a constexpr function or
// conversion function called only there is not emitted.  A declaration in
// the condition is still made.
extern "C" int printf(const char *, ...);

constexpr int from_call() { return 1; }
constexpr int from_init() { return 2; }

struct Converts {
    constexpr operator int() const { return 3; }
};

int made;
struct Counted {
    int n = 4;
    Counted() { ++made; }
    constexpr operator int() const { return 4; }
};

int pick(int which)
{
    int total = 0;
    switch (from_call()) {
    case 1:
        total += which;
        break;
    case 2:
        total -= which;
        break;
    }
    switch (int n = from_init(); from_init()) {
    case 2:
        total += n;
        [[fallthrough]];
    default:
        total += 10;
    }
    switch (Converts c = Converts()) {
    case 3:
        total += 100 + c;
        break;
    }
    switch (Converts()) {
    case 3:
        total += 1000;
        break;
    }
    switch (Counted counted{}) {
    case 4:
        total += counted.n;
        break;
    }
    return total;
}

int main()
{
    int total = pick(5);
    printf("%d %d\n", total, made);
    if (total != 5 + 12 + 103 + 1000 + 4 || made != 1)
        return 1;
    return 0;
}
