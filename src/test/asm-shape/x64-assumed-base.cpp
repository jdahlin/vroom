/* What a function assumes of a value that it has just loaded, that its low bits are zero, is known where the
 * function is inlined: the base goes into the address, once, and nothing asks whether it is aligned.
 *
 * Why: V8 reads each compressed pointer so, base | offset with __builtin_assume_aligned(base, 4 GB).  The assumption
 * went with the accessor's own optimization, and what inlined it added in a register and tested the base in
 * 172 places of js-objects.cc, with a call that ends the program in each.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * COUNT: _Z4walk3Obj: \(%r.x,%r.x,1\) = 3
 * COUNT: _Z4walk3Obj: 4Cage5base_E = 1
 * NO-MATCH: _Z4walk3Obj: \t(test|or)
 */
using A = unsigned long; using T = unsigned int;
struct Cage { static A base_; };
constexpr A kAlign = A(1) << 32, kMask = ~(kAlign - 1);
template <typename C> struct S {
  static A base() { A b = C::base_; __builtin_assume((b & kMask) == b); return reinterpret_cast<A>(__builtin_assume_aligned(reinterpret_cast<void*>(b), kAlign)); }
  static A dec(T t) { return base() + t; }
  static A deo(T t) { return base() | t; }
};
struct Obj { A p; Obj field(int o) const { return {S<Cage>::deo(*reinterpret_cast<const T*>(p - 1 + o))}; } int i(int o) const { return *reinterpret_cast<const int*>(p - 1 + o); } };
int walk(Obj o) { return o.field(8).field(12).i(16) + o.field(20).i(4); }
