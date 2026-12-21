/* cxx-run-flags: -std=c++20 -fsema2 */
// [impl.clang]: the typedef-names __builtin_va_list, __int128_t and
// __uint128_t, which no declaration introduces.
int format(const char *, __builtin_va_list, __int128_t *, __uint128_t *)
{
    return sizeof(__int128_t);
}

int main()
{
    return sizeof(__int128_t) + sizeof(__uint128_t) - 32;
}
