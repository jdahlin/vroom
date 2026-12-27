/* a + (i + 40) is computed as (a + i) + 40, a + i where the offset was: the offset has no value
   there, and showed an address.  (-O1 folds the address into the access.) */
/* LEVELS -O2 */
/* PRINT at */
__attribute__((noinline)) int f(char *a, long i)
{
    long at = i + 40;
    char *q = a + at; /* STOP */
    return *q + q[1];
}
char big[100];
int main(void) { return f(big, 2); }
