/* [expr.prim.lambda.capture]/15: an array captured by copy is copied element
   by element, also in a constant evaluation */
constexpr int doubled(int i)
{
    int array[] = {i, i * 2, i * 3};
    auto element = [=](int at) { return array[at]; };
    return element(1);
}
static_assert(doubled(3) == 6);

struct Copied {
    int values[2][2];
    int last;
    constexpr Copied() : values{{1, 2}, {3, 4}}, last(9)
    {
    }
    constexpr Copied(const Copied &from)
        : values{{from.values[0][0], 0}, {0, from.values[1][1]}},
          last(from.last + 1)
    {
    }
};
constexpr int copies()
{
    Copied array[2];
    auto one = [array](int i) { return array[i].values[1][1] + array[i].last; };
    auto two = one;
    return two(1) * 100 + one(0);
}
static_assert(copies() == 1514);

int main()
{
    volatile int three = 3;
    if (doubled(three) != 6)
        return 1;
    if (copies() != 1514)
        return 2;
    return 0;
}
