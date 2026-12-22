/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.enum]/5, [stmt.switch]/2 and [dcl.array]/1 of [ext:gnu_int128]
   values no 64-bit word holds */
using u128 = unsigned __int128;
constexpr u128 high = (u128)1 << 70;
enum class Full : u128 { last = ~(u128)0, next };
enum class Short : long { a = high };
void f(long v)
{
    switch (v) {
    case high:
        break;
    }
}
void g(u128 w)
{
    switch (w) {
    case high:
    case (u128)1 << 70:
        break;
    }
}
