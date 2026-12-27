/* cxx-run-requires: os!=windows */
/* An object of more than 65279 sections (each inline function and variable has
   its own and a group): their count and a symbol's section are no 16-bit fields
   ([gabi] SHN_XINDEX, SHT_SYMTAB_SHNDX), as the assembler writes them and the
   linker reads them (Boost.JSON's parse_into) */
constexpr int count = 13500;

template <int Number> inline int variable = Number;

template <int Number> int value()
{
    return variable<Number>;
}

template <typename Type, Type... Number> struct Sequence {
};

template <int... Number> int check(Sequence<int, Number...>)
{
    static int (*const functions[])() = {value<Number>...};
    int next = 0;
    for (auto *function : functions)
        if (function() != next++)
            return 1;
    return next != count;
}

int main()
{
    return check(__make_integer_seq<Sequence, int, count>());
}
