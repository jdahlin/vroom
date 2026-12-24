/* A comparison its branch or select reads from the flags is in no register: less showed what the
   register it never got had */
/* LEVELS -O1 -O2 */
/* PRINT less seen */
int global;
__attribute__((noinline)) int f(int x, int y)
{
    int less = x < y;
    int seen = x;
    if (less)
        global = 4; /* STOP */
    return seen;
}
__attribute__((noinline)) int g(int x, int y, int a, int b)
{
    int above = x > y;
    return above ? a : b;
}
int main(void) { return f(1, 2) - 1 + g(1, 2, 3, 4) - 4; }
