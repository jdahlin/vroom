/* Apple's arm64: va_list is a char *, in the names of functions too, and the
 * unnamed arguments are on the stack, 8 bytes each.  uint64_t's builtins give
 * unsigned long long, and an unnamed bit-field does not align its class.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O1
 * FLAGS: -std=c++20 -fno-exceptions -fno-asynchronous-unwind-tables
 * MATCH: __Z8by_valuePc: ^(LBB\w+:\n)?\tldr\tw0, \[x0\]\n
 * MATCH: __Z12by_referenceRPc: \tadd\tx\d+, x\d+, #8\n
 * MATCH: __Z5printPcPKcz: \tadd\tx\d+, x29, #16\n(?:.*\n)*?\tbl\t_vsnprintf\n
 */
typedef __builtin_va_list va_list;
extern "C" int vsnprintf(char *, unsigned long, const char *, va_list);

int by_value(va_list list)
{
    return __builtin_va_arg(list, int);
}

int by_reference(va_list &list)
{
    return __builtin_va_arg(list, int);
}

int print(char *to, const char *format, ...)
{
    va_list list;
    __builtin_va_start(list, format);
    int length = vsnprintf(to, 10, format, list);
    __builtin_va_end(list);
    return length;
}

struct Unnamed {
    char a;
    int : 5;
    char b;
};
static_assert(sizeof(va_list) == 8);
static_assert(sizeof(Unnamed) == 3 && alignof(Unnamed) == 1);
