/* cxx-run-flags: -std=c++23 -Wno-dangling */
/* [stmt.jump]/2: a goto out of an operand that is evaluated on one path only
   destroys the temporaries made in it, though the operand never ends */
extern "C" int printf(const char *, ...);

struct Loud {
    char name;
    Loud(char c) : name(c) {}
    ~Loud() { printf("~%c ", name); }
};
struct Range {
    const Loud &loud;
    const Loud *begin() const { return &loud; }
    const Loud *end() const { return &loud + 1; }
};
Range range(const Loud &l, int) { return {l}; }
int one(const Loud &, int) { return 1; }

#define LEAVES                                                                 \
    ({                                                                         \
        if (n)                                                                 \
            goto out;                                                          \
        1;                                                                     \
    })

void in_range(bool c, bool n)
{
    for (auto &e : c ? range(Loud('a'), LEAVES) : range(Loud('b'), 0))
        printf("%c ", e.name);
out:
    printf("|range %d%d\n", c, n);
}
void in_conditional(bool c, bool n)
{
    printf("%d ", c ? one(Loud('a'), LEAVES) : 0);
out:
    printf("|conditional %d%d\n", c, n);
}
void in_second(bool c, bool n)
{
    printf("%d ", c ? one(Loud('a'), 0) : one(Loud('b'), LEAVES));
out:
    printf("|second %d%d\n", c, n);
}
void in_and(bool c, bool n)
{
    printf("%d ", c && one(Loud('a'), LEAVES));
out:
    printf("|and %d%d\n", c, n);
}
void in_nested(bool c, bool n)
{
    printf("%d ",
           one(Loud('o'), c ? one(Loud('a'), n || one(Loud('i'), 0)
                                                 ? one(Loud('j'), LEAVES)
                                                 : 0)
                            : 0));
out:
    printf("|nested %d%d\n", c, n);
}

int main()
{
    const bool both[] = {false, true};
    for (bool c : both)
        for (bool n : both) {
            in_range(c, n);
            in_conditional(c, n);
            in_second(c, n);
            in_and(c, n);
            in_nested(c, n);
        }
}
