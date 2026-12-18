/* clang's Sema checks of an asm statement's operands: an input only memory
   satisfies ("m") is an lvalue, and a symbolic operand name is used once. */
void f(int i)
{
    __asm__("" : : "m"(i));
    __asm__("" : : "g"(i + 1));
    __asm__("" : : "m"(i + 1));
    __asm__("" : [data] "=r"(i) : [data] "i"(100));
}

void g(int a)
{
    __asm__("nop" : : "m"((int)(a)));
    __asm__("nop" : "=r"((unsigned)a));
}

/* the label of a declaration is an ordinary, non-empty string literal */
void empty_label(void) __asm__("");
int wide_label asm(L"bar");

void qualifiers(void)
{
    __asm__ volatile volatile("");
    __asm__ inline inline("");
    __asm__ volatile inline("");
}
__asm__ volatile("");
