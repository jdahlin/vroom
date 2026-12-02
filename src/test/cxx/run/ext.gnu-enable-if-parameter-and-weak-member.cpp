/* [ext:gnu_attributes]: a namespace-scope overload whose enable_if names its
   parameter (with unavailable: abseil's ABSL_BAD_CALL_IF) is removed per
   call when the condition is false; weak on a member function's
   out-of-class definition makes its symbol weak (abseil's
   ABSL_ATTRIBUTE_WEAK StatusBuilder::SetCode); symbols = clang's */
struct SV { const char *p; SV(const char *s) : p(s) {} };
constexpr int mask(const char *f) { return f[0] == '$' ? 1 : 0; }
void sub(int *out, SV format) { *out = format.p[0]; }
void sub(int *out, const char *format)
    __attribute__((enable_if(mask(format) != 0, "Bad call trap"), unavailable("bad")));
struct SB {
  int c = 0;
  SB &set(int code);
};
__attribute__((weak)) SB &SB::set(int code) { c = code; return *this; }
int main() { int o = 0; sub(&o, "x"); SB b; b.set(4); return o == 'x' && b.c == 4 ? 0 : 1; }
