/* diag-flags: --target=x86_64-pc-windows-msvc */
/* clang: _alloca is a builtin: neither defined nor declared as another function; a static one is the program's */
void *_alloca(unsigned long long n)
{
    return 0;
}
void block(void)
{
    char *_alloca(int);
}
