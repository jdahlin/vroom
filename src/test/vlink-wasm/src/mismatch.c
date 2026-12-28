/* mismatch.c: calls of functions with other types than mismatch-other.c gives them. */
int wide(int a, int b);
int narrow(int a);
void addressed(void);
extern int outside(int a);

int (*take(void))(int)
{
    return narrow;
}

void *address(void)
{
    return (void *)addressed;
}

int again(int a)
{
    return wide(a, 3);
}

void _start(void)
{
    wide(1, 2);
    narrow(1);
    outside(take()(again(1)) + (address() != 0));
}
