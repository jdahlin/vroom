/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a cast to an enumeration whose values need 65 bits (a negative
   one and one of 2^63 or more) is refused: no 64-bit value models its
   range, and clang's wraps ([dcl.enum]/8) */
enum E { a = -1, b = 0xffffffffffffffffULL };
constexpr E x = static_cast<E>(1);
