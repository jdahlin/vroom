// [ext:clang_builtin_functions] __builtin_object_size's kind as a constant
// expression (glibc's __bos: __USE_FORTIFY_LEVEL > 1), of a pointer whose
// object is not known
__attribute__((noinline)) unsigned long size_of(char *p)
{
    return __builtin_object_size(p, 3 > 1);
}

__attribute__((noinline)) unsigned long size_of_maximum(char *p)
{
    return __builtin_object_size(p, 1 > 3);
}

int main(int argc, char **)
{
    char buffer[8];
    return size_of(buffer + argc) != 0 ||
           size_of_maximum(buffer + argc) != ~0UL;
}
