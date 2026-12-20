/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a 128-bit value beyond the model's 64 bits is refused, never
   read as another value: an unsigned 64-bit value of 2^63 or more
   converted to __int128, a double to __int128 beyond 64 bits; out of
   __int128's range is still clang's error */
int f()
{
    return (double)(__int128)18446744073709551615ULL > 0;
}
constexpr __int128 x = (__int128)1.0;
constexpr __int128 y = (__int128)1e30;
constexpr __int128 z = (__int128)1e40;
