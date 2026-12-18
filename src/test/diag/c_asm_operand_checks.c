/* clang's Sema checks of an asm statement's operands: an input only memory
   satisfies ("m") is an lvalue, and a symbolic operand name is used once. */
void f(int i)
{
    __asm__("" : : "m"(i));
    __asm__("" : : "g"(i + 1));
    __asm__("" : : "m"(i + 1));
    __asm__("" : [data] "=r"(i) : [data] "i"(100));
}
