/* [ext:gnu_attributes]: an access through a type with may_alias reads what a
   store of another type wrote, as char's does; of a class, its members' */
typedef unsigned __attribute__((__may_alias__)) any_word;
struct __attribute__((__packed__, __may_alias__)) Loaded {
    unsigned value;
};
[[gnu::noinline]] static unsigned words(float *p, const any_word *at, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) {
        *p = static_cast<float>(i);
        sum += *at;
    }
    return sum;
}
[[gnu::noinline]] static unsigned members(float *p, const void *at, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) {
        *p = static_cast<float>(i);
        sum += static_cast<const Loaded *>(at)->value;
    }
    return sum;
}
int main()
{
    unsigned expected = 0;
    for (int i = 0; i < 9; i++)
        expected += __builtin_bit_cast(unsigned, static_cast<float>(i));
    float real = 0;
    if (words(&real, reinterpret_cast<const any_word *>(&real), 9) != expected)
        return 1;
    if (members(&real, &real, 9) != expected)
        return 2;
    return 0;
}
