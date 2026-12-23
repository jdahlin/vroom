/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* cxx-run-requires: os!=windows */
/* [impl.clang]: __int128's predeclared typedef-names in an explicit type
   conversion of functional notation ([expr.type.conv]) */
__uint128_t powers[] = {__uint128_t(10ull) * 10000000000000000000ull};

int main()
{
    int small = -3;
    __int128_t wide = __int128_t(small);
    return (unsigned long long)(powers[0] >> 64) != 5 ||
           (unsigned long long)(wide >> 64) != ~0ull;
}
