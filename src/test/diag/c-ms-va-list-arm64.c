//% flags --target=aarch64-linux-gnu
/* the Microsoft va_list is x86-64's alone: a copy was of the target's own 32 bytes, over the stack */
void f(char *from)
{
    char *to;
    __builtin_ms_va_copy(to, from);
    __builtin_ms_va_end(to);
}
