/* (x + 100) * 7 is computed as x * 7 + 700, x * 7 where the sum was: sum has no value there, and
   showed 35 */
/* LEVELS -O1 -O2 */
/* PRINT sum */
__attribute__((noinline)) long f(long x)
{
    long sum = x + 100;
    long product = sum * 7; /* STOP */
    return product;
}
int main(void) { return f(5) != 735; }
