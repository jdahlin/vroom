/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: enumerations in constant expressions: a const variable of
   enumeration type is potentially-constant ([expr.const]/3), a volatile
   one is not read; casts at the 64-bit boundaries of an enumeration's
   values ([dcl.enum]/8, [expr.static.cast]/10), as clang */
enum K { k = 1 };
const K ck = k;
static_assert(ck == k);
const volatile K cv = k;
static_assert(cv == k);
enum U { u0 = 0xffffffffffffffffULL };
constexpr U y = static_cast<U>(5);
enum S { s0 = -1, s1 = 0x7fffffffffffffffLL };
constexpr S z = static_cast<S>(-5);
