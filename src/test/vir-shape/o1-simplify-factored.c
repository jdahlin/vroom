// -O1: the sum that factor-sums makes of the products' factors is the sum the function has.
// ROW: simplify-factored
// LEVEL: -O1
// STAGE: simplify-factored
// COUNT: both: = add: 1
// COUNT: both: = mul: 1
unsigned both(unsigned x, unsigned y, unsigned *sum)
{
    *sum = x + y;
    return x * 7 + y * 7;
}
