/* Functions emitted only because something refers to them (inline, template, static: clang's
 * deferred declarations) come right after the first function that refers to them, depth first in
 * the order of its references (CodeGenModule::EmitDeferred); functions defined anyway keep their
 * order.  helper_b and helper_a follow first (which calls b first), leaf follows helper_a, and
 * second is not moved up.
 *
 * Why: vcc emitted them in symbol order, which for C++ is declaration order: nlohmann/json's
 * vector<char>::emplace_back and its libc++ helpers lay 90 KB apart at -O0, twice clang's
 * instruction cache misses.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * ORDER: _Z5firstv _Z8helper_bv _Z8helper_av _Z4leafv _Z6secondv _Z8helper_cv
 */
inline int leaf() { return 1; }
inline int helper_c() { return 3; }
inline int helper_a() { return leaf() + 1; }
inline int helper_b() { return 2; }

int first() { return helper_b() + helper_a(); }
int second() { return helper_c(); }
