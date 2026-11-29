/* [ext:gnu_library_builtins] int __builtin_eh_return_data_regno(int): the
   DWARF number of the register that passes exception data N (0 or 1) to a
   landing pad (x86-64: rax, rdx; arm64: x0, x1), a constant expression
   (libc++abi's cxa_personality.cpp). */
#if !__has_builtin(__builtin_eh_return_data_regno)
#error "__has_builtin"
#endif
#if !__has_constexpr_builtin(__builtin_eh_return_data_regno)
#error "__has_constexpr_builtin"
#endif

constexpr int first = __builtin_eh_return_data_regno(0);
constexpr int second = __builtin_eh_return_data_regno(1);
static_assert(first == 0);
static_assert(second == 1);

template <int N> struct reg {
    static constexpr int value = __builtin_eh_return_data_regno(N);
};

int main()
{
    int array[__builtin_eh_return_data_regno(1) + 1];
    if (sizeof array != 2 * sizeof(int))
        return 1;
    if (reg<1>::value != 1)
        return 2;
    return __builtin_eh_return_data_regno(0) + first + second - 1;
}
