// [dcl.attr.grammar]/6: clang's unsafe_buffer_usage says nothing about what
// is generated (partition_alloc)
extern "C" int printf(const char *, ...);
[[clang::unsafe_buffer_usage]] [[clang::always_inline]] inline int f(int x)
{
    return x + 1;
}
[[clang::unsafe_buffer_usage]] int g(int);
int g(int x) { return x * 2; }
int main()
{
    printf("%d %d\n", f(1), g(2));
    return f(1) != 2 || g(2) != 4;
}
