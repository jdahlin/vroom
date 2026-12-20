/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [ext:gnu_int128] the declarations clang accepts, and what is
   not analysed or lowered yet: constants beyond 64 bits, objects */
__int128 a;
unsigned __int128 b;
signed __int128 c;
constexpr __int128 d = 1;
constexpr __int128 e = d * d;
__int128 f(__int128 x);
