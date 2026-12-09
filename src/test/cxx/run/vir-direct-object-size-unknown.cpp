// [ext:clang_builtin_functions] __builtin_object_size of a pointer that is no
// known object: -1 for types 0 and 1, 0 for 2 and 3 (an unevaluated operand)
/* cxx-run-vflags: -fvir-cxx=only */
__attribute__((noinline)) unsigned long sizes(char *p, int *calls)
{
    unsigned long a = __builtin_object_size(p, 0);
    unsigned long b = __builtin_object_size(p, 1);
    unsigned long c = __builtin_object_size(p, 2);
    unsigned long d = __builtin_object_size(p + ++*calls, 3);
    return (a == ~0UL) + 2 * (b == ~0UL) + 4 * (c == 0) + 8 * (d == 0);
}

int main()
{
    char buffer[8];
    int calls = 0;
    volatile char *volatile p = buffer;
    return sizes(const_cast<char *>(const_cast<char *>(buffer)), &calls) != 15 ||
           calls != 0;
}
