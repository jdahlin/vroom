/* mismatch-other.c: the definitions, and an import named with no type first. */
void outside(void);

int wide(long long a)
{
    return (int)a;
}
int narrow(int a)
{
    return a + 1;
}
int addressed(int a)
{
    return a;
}
void *other(void)
{
    return (void *)outside;
}
