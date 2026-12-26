/* [ext:gnu_asm_statements]: the address of a memory operand whose subscript is known only after a call is inlined or
   dropped; a narrower subscript is extended as its type says.  %H names the eight bytes after the operand's address */
extern char bytes[8];
char bytes[8];
struct Pair {
    long long first, second;
} pair = {1, 2};
int called;
int count()
{
    return called++;
}
#if defined(__x86_64__)
static long long far(char *at)
{
    return reinterpret_cast<long long>(at) - reinterpret_cast<long long>(bytes);
}
#endif
int main()
{
#if defined(__x86_64__)
    char *at = nullptr;
    asm("leaq %1, %0" : "=r"(at) : "m"(bytes[(count(), 0xfffffff0u)]));
    if (far(at) != 0xfffffff0)
        return 1;
    asm("leaq %1, %0" : "=r"(at) : "m"(bytes[(count(), static_cast<unsigned char>(0xf0))]));
    if (far(at) != 0xf0)
        return 2;
    asm("leaq %1, %0" : "=r"(at) : "m"(bytes[(count(), static_cast<signed char>(-16))]));
    if (far(at) != -16)
        return 3;
    asm("leaq %1, %0" : "=r"(at) : "m"(bytes[(count(), static_cast<unsigned short>(0xfff0))]));
    if (far(at) != 0xfff0)
        return 4;
    long long value = 0;
    Pair local = {3, 4};
    asm("movq %H1, %0" : "=r"(value) : "m"(pair));
    if (value != 2)
        return 5;
    asm("movq %H1, %0" : "=r"(value) : "m"(local));
    if (value != 4)
        return 6;
    if (called != 4)
        return 7;
#endif
    return 0;
}
