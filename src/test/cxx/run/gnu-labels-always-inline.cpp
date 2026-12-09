/* [ext:gnu_labels_as_values], [stmt.goto] labels in an always_inline
   function inlined twice; one that takes a label's address is called */
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);
__attribute__((always_inline)) inline int plain(int i)
{
    int n = 0;
again:
    if (n < i) {
        n++;
        goto again;
    }
    if (i)
        goto done;
    n = 7;
done:
    return n;
}
__attribute__((always_inline)) inline int computed(int i)
{
    void *to = &&one;
    if (i)
        to = &&two;
    goto *to;
one:
    return 1;
two:
    return 2;
}
int main(int argc, char **)
{
    printf("%d %d %d %d\n", plain(argc + 2), plain(argc - 1), computed(argc),
           computed(argc - 1));
}
