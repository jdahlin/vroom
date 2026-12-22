/* -fsema2's accesses of _Atomic objects on arm64: ldar, stlr, and an
 * ldaxr/stlxr loop for a read-modify-write (the instructions are written as
 * their encodings).
 *
 * Why: a plain ldr or str is not sequentially consistent, and the programs'
 * results are the same.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: load: \t\.inst\t0x88dffc
 * MATCH: store: \t\.inst\t0x889ffc
 * MATCH: add: \t\.inst\t0x885ffc
 * MATCH: add: \t\.inst\t0x880.fc
 * MATCH: add_wide: __atomic_fetch_add_16
 */
_Atomic(int) v;
extern "C" {
int load() { return v; }
void store(int x) { v = x; }
void add(int x) { v += x; }
_Atomic(__int128) w;
void add_wide(__int128 x) { w += x; }
}
