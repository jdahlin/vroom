/* vcc-requires: x86_64 */
/* An asm that names ah, and right behind it an instruction of the code generator's that
   needs a REX prefix (the address of a variable): the assembler took the ah for that
   instruction's as well, and refused it. */
unsigned long found;

__attribute__((noinline)) void keep(unsigned long *in, unsigned long value)
{
    *in = value;
}

int main(void)
{
    unsigned long low = 0x1234;
    __asm__("xchgb %%al, %%ah" : "+a"(low));
    keep(&found, low);
    return found != 0x3412;
}
