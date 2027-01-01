/* #pragma redefine_extname old new: the symbol of the external function or variable `old` is `new`, declared before the
   pragma or after it, the names from a macro too (compiler-rt's atomic.c); one defined already keeps its name */
int printf(const char *, ...);
#define JOIN_TOKENS(a, b) a##b
#define JOIN(a, b) JOIN_TOKENS(a, b)
#define SYMBOL(name) JOIN(__USER_LABEL_PREFIX__, name)
#pragma redefine_extname before_c SYMBOL(before)
int before_c(void)
{
    return 1;
}
int declared_c(void);
#pragma redefine_extname declared_c SYMBOL(declared)
int declared_c(void)
{
    return 2;
}
#pragma redefine_extname variable_c SYMBOL(variable)
int variable_c = 3;
int defined(void)
{
    return 4;
}
#pragma redefine_extname defined never_made
int in_block(void)
{
#pragma redefine_extname block_c SYMBOL(variable)
    extern int block_c;
    return block_c;
}
/* no use before the pragma: an operand of sizeof, and a function that is made
   after everything else (#1983) */
int late_c(void);
static int deferred(void)
{
    return late_c();
}
int size = sizeof(late_c());
#pragma redefine_extname late_c SYMBOL(before)
int uses_late(void)
{
    return late_c() + deferred();
}
int before(void);
int declared(void);
extern int variable;
int main(void)
{
    printf("%d %d %d %d %d\n", before(), declared(), variable, defined(), in_block());
    if (uses_late() != 2)
        return 2;
    return before() != before_c() || &variable != &variable_c;
}
