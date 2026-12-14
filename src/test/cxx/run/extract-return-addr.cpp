// [ext:gnu_library_builtins] __builtin_extract_return_addr is the pointer
// itself on arm64 and x86-64.
int main()
{
    int x = 0;
    void *p = &x;
    if (__builtin_extract_return_addr(p) != p)
        return 1;
    if (__builtin_extract_return_addr(__builtin_return_address(0)) !=
        __builtin_return_address(0))
        return 2;
    return 0;
}
