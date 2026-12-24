/* [ext:gnu_attributes] always_inline and noinline are a constructor's and a destructor's too,
 * written out, defaulted, or a class template's.  The analysis dropped them there, and at -O0 each
 * default-initialized skvx::Vec of Skia made a call for every half of every half of its lanes:
 * (the rewrite of the analysis, for defaulted ones) its blurs ran 1.8 times clang's instructions.  A constructor without the attribute stays a call
 * at -O0, one that is noinline at every level.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -fsema2 -std=c++20
 * NO-TEXT: written: callq\t_ZN7Written
 * NO-TEXT: defaulted: callq\t_ZN9Defaulted
 * NO-TEXT: copied: callq\t_ZN9Defaulted
 * NO-TEXT: nested: callq\t_ZN3Vec
 * TEXT: plain: callq\t_ZN5PlainC
 * TEXT: kept: callq\t_ZN4KeptC
 */
#define AI __attribute__((always_inline))
template <int N, class T> struct Vec { Vec<N / 2, T> lo, hi; AI Vec() = default; };
template <class T> struct Vec<1, T> { T val = {}; AI Vec() = default; };
struct Part { Part(); Part(const Part &); ~Part(); };
struct Defaulted {
    Part part;
    AI Defaulted() = default;
    AI Defaulted(const Defaulted &) = default;
    AI ~Defaulted() = default;
};
struct Written { int a; AI Written() { a = 3; } AI ~Written() { a = 0; } };
struct Plain { int a; Plain() { a = 3; } };
struct Kept { int a; __attribute__((noinline)) Kept() { a = 3; } };
extern "C" {
void use(void *);
void written() { Written t; use(&t); }
void defaulted() { Defaulted t; use(&t); }
void copied(Defaulted *x) { Defaulted t(*x); use(&t); }
void nested() { Vec<8, short> v; use(&v); }
void plain() { Plain t; use(&t); }
void kept() { Kept t; use(&t); }
}
