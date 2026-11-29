// [ext:clang_attributes] clang::unsafe_buffer_usage is for a warning only.
struct s {
    [[clang::unsafe_buffer_usage]] inline void set(int *p);
    [[clang::unsafe_buffer_usage]] int *q = nullptr;
};
[[clang::unsafe_buffer_usage]] __attribute__((always_inline)) inline void
s::set(int *p)
{
    q = p;
}
int main()
{
    s x;
    int v = 3;
    x.set(&v);
    return *x.q - 3;
}
