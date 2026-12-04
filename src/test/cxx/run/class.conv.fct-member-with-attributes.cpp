/* [class.conv.fct]: a conversion function, also in libc++'s spelling
   (attributes and constexpr before it). */
struct S {
    operator int() const { return 1; }
};
int i = S();
struct L {
    __attribute__((__visibility__("hidden"))) constexpr operator bool() const noexcept { return true; }
};
static_assert(L());
int main()
{
    if (i != 1)
        return 1;
    L l;
    if (!l)
        return 2;
    return 0;
}
