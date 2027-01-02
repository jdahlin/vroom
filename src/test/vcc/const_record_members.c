/* A read of a member of a constant record gives that member's value: the members' places are bits in the front end, bytes
   in the reader, which answered a read of `last` with `second`. */
struct Row {
    char first, second, rest[6], last;
    int number;
    struct {
        short low, high;
    } range;
};

static const struct Row rows[] = {
    {1, 2, {3, 4, 5, 6, 7, 8}, 9, 10, {11, 12}},
    {21, 22, {23, 24, 25, 26, 27, 28}, 29, 30, {31, 32}},
};

static int first_last(void)
{
    return rows[0].last;
}
static int second_last(void)
{
    return rows[1].last;
}
static int numbers(void)
{
    return rows[0].number + rows[1].number;
}
static int ranges(void)
{
    return rows[0].range.high * 100 + rows[1].range.low;
}

int main(void)
{
    if (first_last() != 9 || second_last() != 29)
        return 1;
    if (numbers() != 40 || ranges() != 1231)
        return 2;
    return 0;
}
