/* diag-vxx-flags: --target=x86_64-linux-gnu -std=c++23 */
/* [expr.pre]/4: the mathematical value of an overflow, and [stmt.switch]/2, of
   integers of any width */
constexpr _BitInt(200) h = (((_BitInt(200))1 << 198) - 1) * 2 + 1;
constexpr _BitInt(200) a = h + 1;
constexpr _BitInt(200) b = h * h;
constexpr __int128 m = (((__int128)1 << 126) - 1) * 2 + 1;
constexpr __int128 c = m + 1;
constexpr __int128 d = m * m;
constexpr __int128 e = -(-m - 1);
constexpr _BitInt(100) f = -((_BitInt(100))1 << 98) * 3;
constexpr int g = 2147483647 + 1;
constexpr long k = -9223372036854775807L * 4;
int f(_BitInt(200) x) { switch (x) { case (_BitInt(200))1 << 190: return 1; case ((_BitInt(200))1 << 189) * 2: return 2; case -5: return 3; } return 0; }
