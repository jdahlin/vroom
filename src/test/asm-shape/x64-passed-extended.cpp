/* A narrow argument is extended to 32 bits already.
 *
 * Why: GCC's and clang's callers extend a char, a short and a bool they pass on x86-64 System V, and
 * clang's callees read the extension; arm64 leaves it to the callee, Windows x64 to both.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * WITHOUT: _Z4halfs: movsw|movz
 * WITHOUT: _Z5belowh: movz.*%dil
 * WITHOUT: _Z4bothbb: movz.*%dil|movz.*%sil
 * WITH: _Z4wideh: movl
 */
short half(short a) { return a >> 1; }
bool below(unsigned char a) { return a < 9; }
int both(bool a, bool b) { return a + b; }
/* never: extended to 32 bits, no further */
unsigned long wide(unsigned char a) { return a; }
