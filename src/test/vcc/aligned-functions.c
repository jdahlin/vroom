/*% skip when=os:emscripten why=a function's address is its index in the table: no alignment to see */
/* aligned on a function, on a declaration before its definition or on the definition */
int printf(const char *, ...);
int declared(void) __attribute__((aligned(64)));
int between(void)
{
    return 1;
}
int declared(void)
{
    return 2;
}
__attribute__((aligned(128))) int defined(void)
{
    return 3;
}
__attribute__((noinline)) static unsigned long rest(int (*f)(void), unsigned long alignment)
{
    return (unsigned long)f % alignment;
}
int main(void)
{
    printf("%lu %lu %d\n", rest(declared, 64), rest(defined, 128), between() + declared() + defined());
    return 0;
}
