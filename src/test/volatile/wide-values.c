/* A volatile object held in memory but computed with (__int128, _BitInt, _Complex, long double, a vector) is
   read once, where it is loaded, and an assignment's value is the one stored: the object is not read again.
   A record cast to its own type is still the volatile object. */
typedef __int128 I;
typedef _BitInt(100) B;
typedef _Complex double C;
struct P { long a, b; };
struct F { unsigned a : 3; I w : 125; };
/* ld 0 st 2 */ long assign(volatile I *s) { return *s = 5; }
/* ld 2 st 2 */ long increment(volatile I *s) { return ++*s; }
/* ld 2 st 2 */ long post_increment(volatile I *s) { return (*s)++; }
/* ld 2 st 2 */ long compound(volatile I *s) { return *s -= 3; }
/* ld 2 st 2 */ long shift(volatile I *s) { return *s <<= 3; }
/* ld 0 st 2 */ long bitint_assign(volatile B *s) { return *s = 5; }
/* ld 2 st 2 */ long bitint_post_increment(volatile B *s) { return (*s)++; }
/* ld 0 st 2 */ double complex_part(volatile C *s, double a, double b) { return __real__(*s = __builtin_complex(a, b)); }
/* ld 2 st 0 */ void cast(volatile struct P *s) { (struct P)*s; }
/* ld 2 st 0 */ void cast_void(volatile struct P *s) { (void)(struct P)*s; }
/* ld 2 st 0 */ long cast_member(volatile struct P *s) { return ((struct P)*s).a; }
/* ld 2 st 0 */ long comma_member(volatile struct P *s) { return (0, *s).a; }
/* (both parts are written.  A float complex is read whole, in one access; clang reads its parts) */
typedef _Complex float D;
/* ld 1 st 2 */ void complex_increment(volatile D *s) { ++*s; }
/* ld 1 st 2 */ void complex_post_increment(volatile D *s) { (*s)++; }
/* ld 1 st 2 */ float complex_decrement_value(volatile D *s) { return __real__(--*s); }
/* ld 2 st 2 */ double complex_double_decrement(volatile C *s) { return __real__((*s)--); }
