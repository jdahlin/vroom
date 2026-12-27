//% flags -fexceptions
/* [impl.clang]: what a constant condition does not choose has no code, so
   the functions only it names are not emitted (the .symbols file); a call of
   a [[noreturn]] function ([dcl.attr.noreturn]/2) or of GNU's noreturn ends
   its block; a switch on a constant starts at its label ([stmt.switch]/5),
   and a jump still leads into what the condition skips ([stmt.goto]). */
extern "C" int puts(const char *);
template <int N> int made() { return N; }
constexpr bool larger(const int &a, int b) { return a > b; }

struct Counted {
    int v;
    ~Counted() { puts("destroyed"); }
    [[noreturn]] void leave() { throw v; }
    [[noreturn]] int value() { throw v + 1; }
};

__attribute__((noreturn)) static void leave_gnu(int v);
static void leave_gnu(int v)
{
    throw v;
}

int chosen(bool b)
{
    Counted c{4};
    return b ? 3 : c.value();
}

int unreached()
{
    leave_gnu(6);
    return made<100>();
}

int into_skipped(int n)
{
    if (n)
        goto inside;
    if (sizeof(int) == 1) {
        n = made<101>();
    inside:
        return n + 1;
    }
    return 0;
}

int main()
{
    int i = 0;
    bool b = i == 0;
    if (larger(1, 2))
        return made<102>();
    if (b || larger(3, 2))
        i++;
    if (sizeof(int) != 4 && made<103>())
        return 1;
    if ((sizeof(int) == 4 ? 1 : made<104>()) != 1)
        return 2;
    if (into_skipped(0) != 0 || into_skipped(4) != 5)
        return 3;

    try {
        Counted c{3};
        c.leave();
    } catch (int thrown) {
        if (thrown != 3)
            return 4;
    }
    try {
        chosen(false);
        return 5;
    } catch (int thrown) {
        if (thrown != 5)
            return 6;
    }
    try {
        unreached();
        return 7;
    } catch (int thrown) {
        if (thrown != 6)
            return 8;
    }
    if (chosen(true) != 3)
        return 9;

    int seen = 0;
    for (int n = 0;; n++) {
        switch (2) {
        case 1:
            seen = made<105>();
        case 2:
            if (n == 3)
                goto out;
            seen++;
            break;
        default:
            seen = made<106>();
        }
        if (n > 5)
            return 10;
    }
out:
    if (seen != 3)
        return 11;
    switch (7) {
    case 1:
        return made<107>();
    }
    switch (sizeof(int)) {
        int q;
    default:
        q = 2;
        seen += q;
    case 9 ... 12:
        seen++;
    }
    do {
        switch (-1) {
        case -3 ... 0:
            continue;
        }
        return 12;
    } while (false);
    while (true) {
        if (seen++ > 8)
            break;
    }
    puts("done");
    return seen != 10;
}
