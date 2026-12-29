// [ext:gnu_attributes] aligned: a template argument's type is without the typedef-names it was written with, so a call
// through a parameter of it has a result of the type's own alignment, whatever other functions return (the sanitizers'
// StrtoimaxImpl, beside a function whose result is of an unaligned typedef-name)
typedef long unaligned_long __attribute__((aligned(1)));
auto load(void *p) { return *(unaligned_long *)p; }
unaligned_long loaded(void *p) { return *(unaligned_long *)p; }

template <typename Fn>
static inline auto convert(Fn real, const char *text, int base) -> decltype(real(nullptr, 0))
{
    auto result = real(text, base);
    static_assert(alignof(decltype(result)) == alignof(long));
    return result;
}
template <typename Fn, typename... Rest> auto apply(Fn &&f, Rest... rest)
{
    auto result = f(rest...);
    return result;
}
static long digits(const char *text, int base)
{
    long value = 0;
    while (*text)
        value = value * base + (*text++ - '0');
    return value;
}
static unaligned_long (*odd)(const char *, int) = digits;

int main()
{
    char bytes[sizeof(long) + 1] = {};
    bytes[1] = 7;
    return convert(digits, "42", 10) == 42 && convert(odd, "11", 2) == 3 && apply(digits, "12", 8) == 10 &&
                   (load(bytes + 1) & 0xff) == 7 && (loaded(bytes + 1) & 0xff) == 7
               ? 0
               : 1;
}
