/* a lane-by-lane builtin of a class type: an error (an empty one has no size to divide by) */
struct Empty {
} empty;
struct Pair {
    int a, b;
} pair;
void f(void)
{
    __builtin_elementwise_popcount(empty);
    __builtin_elementwise_bitreverse(pair);
}
