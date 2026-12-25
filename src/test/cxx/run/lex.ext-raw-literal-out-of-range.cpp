/* cxx-run-flags: -std=c++20 -fsema2 -Werror */
// [lex.ext]/4: a raw literal operator or a literal operator template takes the spelling, of no floating-point type
extern "C" int printf(const char *, ...);
const char *operator""_raw(const char *text) { return text; }
template <char... C> int operator""_count() { return sizeof...(C); }
int main() { printf("%s %s %d\n", 1e5000_raw, 1e-5000_raw, 1e5000_count); }
