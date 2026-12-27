// [expr.cond]: a conditional that selects one of two constants evaluates its
// condition in full, so what the condition calls is emitted at -O0; one that
// branches does not evaluate a constant right operand of &&.
template <int N> constexpr int value() { return N; }

int choose(int c, int x, int y)
{
    int selected = (c == 3 && value<1>() == 1) ? 10 : 20;
    int branched = (c == 3 && value<2>() == 2) ? x : y;
    return selected + branched;
}

int main()
{
    if (choose(3, 1, 2) != 11)
        return 1;
    if (choose(4, 1, 2) != 22)
        return 2;
    return 0;
}
