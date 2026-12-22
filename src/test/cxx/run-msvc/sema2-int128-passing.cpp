// std: c++20
/* cxx-run-flags: -fsema2 */
/* [abi:calls] how __int128, _Float16 and a class of one _Float16 alone are
   passed on Windows x64, as clang passes them: each function is also called
   through a type of the registers it is to read */
extern "C" int printf(const char *, ...);
typedef __int128 I;
struct H {
    _Float16 h;
};

__attribute__((noinline)) I add(I a, I b)
{
    return a + b;
}
__attribute__((noinline)) H same(H x)
{
    return x;
}

int main()
{
    I a = static_cast<I>(1) << 80, b = 7;
    /* (an argument of 16 bytes is the address of a copy) */
    auto by_address = reinterpret_cast<I (*)(const I *, const I *)>(&add);
    I sum = by_address(&a, &b);
    /* (two bytes are an integer register, argument and result) */
    auto by_value = reinterpret_cast<unsigned short (*)(unsigned short)>(&same);
    printf("%d %d %x\n", static_cast<int>(sum >> 80), static_cast<int>(sum),
           by_value(0x3c00));
}
