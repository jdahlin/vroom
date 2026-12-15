// -O1: (x + j) * k - c repeated folds to one product and one addition, as clang's reassociation.
// Why: loop_unroll's hash_func2 applied three times is three multiplies without it.
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: h: mul: 1
int h(int s)
{
    s = 914237 * (s + 12345) - 13;
    s = 914237 * (s + 12345) - 13;
    return 914237 * (s + 12345) - 13;
}
// COUNT: chain_minus: sub: 0
// COUNT: chain_minus: add: 1
// COUNT: chain_times: mul: 1
// COUNT: spread: mul: 1
// COUNT: spread: add: 1
int chain_minus(int x)
{
    return (x - 3) + 5 - 9;
}
int chain_times(int x)
{
    return x * 3 * 5 * 7;
}
int spread(int x)
{
    return (x + 3) * 5;
}
// COUNT: spread_shift: shl: 1
// COUNT: spread_shift: add: 1
int spread_shift(int x)
{
    return (x + 3) << 2;
}
// COUNT: bits_chain: = xor: 1
// COUNT: bits_chain: = and: 1
// COUNT: bits_chain: = or: 1
unsigned bits_chain(unsigned x)
{
    return (((x ^ 5) ^ 3) & 0xff0 & 0x3c) | 5 | 8;
}
// COUNT: self_difference: sub: 0
// COUNT: self_difference: add: 0
int self_difference(int x)
{
    return x - (x - 5);
}
// COUNT: scaled_difference: mul: 1
// COUNT: scaled_difference: add: 1
int scaled_difference(int x)
{
    return (x - 3) * -2;
}
