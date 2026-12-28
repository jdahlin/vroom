//% flags -Isrc/test/cxx/run
/* [cpp.cond]/2, [lex.header]/2: a // or slash-star in the header-name of a
   __has_include begins no comment ([impl.clang]) */
#if !__has_include(<units//forced-include.h>)
#error "found with two slashes"
#endif
#if __has_include(<units/*forced-include.h>) || 0 // > a comment
#error "no such header"
#endif
#if defined(__has_include) && __has_include(<units//forced-include.h>) && 1
#include <units//forced-include.h>
#endif
#if 1 < 2 /* a comment > here */ && 3 // > and one
constexpr int less = 1 < 2 // > 3
    ;
#endif

/* (outside a directive a < is an operator) */
constexpr int include = 0, two = 2;
constexpr bool compared = include <two// > 1
    ;

forced::identity_t<int> main() { return less && compared ? 0 : 1; }
