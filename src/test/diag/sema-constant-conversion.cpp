/* diag-vxx-flags: -std=c++20 */
/* [impl.clang] -Wconstant-conversion: none for a value whose low bits the type
   keeps, or in a discarded statement */
void f(unsigned short); void g(signed char);
struct X { static const unsigned short m = 0 - 1; static constexpr unsigned char n = 300; static const unsigned char o = 301; };
constexpr unsigned char gc = 302; unsigned char gv = 303; const unsigned char gk = 304;
template <int N> struct Y { static constexpr unsigned char n = N + 1; }; int y = Y<400>::n;
inline constexpr unsigned char gi = 305;
void h() {
    f(-1); f(0u - 1u); f(-65536); f(-65537); f(65536); g(-129); g(255u); g(200 + 55); g(-1); g(-200);
    constexpr unsigned char lc = 306; static constexpr unsigned char ls = 307;
    if constexpr (sizeof(int) == 8) { constexpr unsigned char d = 308; unsigned char e = 309; f(65537); }
    if constexpr (sizeof(int) == 4) ; else { f(65538); }
}
