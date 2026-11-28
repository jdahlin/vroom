// [impl.clang]: an if whose condition evaluates to a constant emits only
// the substatement it selects, even at -O0, so the variables read only in
// the condition are not referred to (no definition emitted); a dead
// substatement with a label in it is kept.
struct Index {
    constexpr Index() = default;
    constexpr Index(int) {}
    unsigned value = 7;
};
struct Details {
    Index owner = 0;
    unsigned count = 0;
};
inline constexpr Details no_details{};
constexpr Index none = 0;
constexpr int limit = 3;
static int calls;
static int touch() { return ++calls; }

static int jump_in(int k)
{
    int r = 0;
    if (k)
        goto inside;
    if (limit > 5) {
    inside:
        r = 10;
    }
    return r;
}

static int dead_case(int k)
{
    int r = 0;
    switch (k) {
    case 0:
        if (limit < 0) {
        case 1:
            r = 2;
        }
        break;
    }
    return r;
}

int main()
{
    if (no_details.owner.value != 7 || none.value != 7 || no_details.count)
        return 1;
    if (limit == 3)
        touch();
    else
        return 2;
    if (limit != 3)
        return 3;
    if (!touch())
        return 4;
    if (calls != 2)
        return 5;
    if (jump_in(1) != 10 || jump_in(0) != 0)
        return 6;
    if (dead_case(1) != 2 || dead_case(0) != 0)
        return 7;
    return 0;
}
