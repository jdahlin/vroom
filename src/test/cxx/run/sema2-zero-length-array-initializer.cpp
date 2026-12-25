/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_zero_length_array]: a member array of a bound the arguments make
   zero, with a default member initializer */
template <unsigned long Length, unsigned long Padding = 0> struct Table {
    short offsets[Length] = {};
    char pad[Padding] = {};
};

int main()
{
    Table<4> none;
    Table<4, 2> some;
    if (sizeof(none) != 8 || sizeof(some) != 10)
        return 1;
    return none.offsets[3] + some.pad[1];
}
