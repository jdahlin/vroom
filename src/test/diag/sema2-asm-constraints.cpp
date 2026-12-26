/* As C++: the constraints an asm operand may have are the target's, as clang's: a letter it lacks, an output
   with no place, a matching constraint that names no output, a hard register in braces. */
void letters(int a, int b)
{
    __asm__("" : "=r"(a) : "k"(b));
    __asm__("" : "=r"(a) : "w"(b));
    __asm__("" : ""(a));
    __asm__("" : "=&"(a));
    __asm__("" : "=n"(a));
    __asm__("" : "=rn"(a));
    __asm__("" : "=@cchi"(a));
    __asm__("" : : "&r"(a));
    __asm__("" : : "{rsi}"(a));
}

void matching(int a, int b)
{
    __asm__("" : "=r"(a) : "0"(b));
    __asm__("" : "=r"(a) : "1"(b));
    __asm__("" : "+r"(a) : "0"(b));
    __asm__("" : [x] "=r"(a) : "[x]"(b));
    __asm__("" : [x] "=r"(a) : "[y]"(b));
}
