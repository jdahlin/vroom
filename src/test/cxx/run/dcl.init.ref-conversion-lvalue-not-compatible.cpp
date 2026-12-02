/* [dcl.init.ref]/5.1.2, [over.match.ref]: a non-const lvalue reference to
   an enumeration binds no class object whose conversion functions yield
   lvalues of another type (operator const char *&()): operator+=(Builtin&,
   int) is not viable for cursor += 2, the member one is chosen (V8's
   JsonParser LocalCursor in json-parser.cc) */
enum class Builtin : int { a, b, c };
constexpr Builtin &operator+=(Builtin &b, const int o) { b = static_cast<Builtin>(static_cast<int>(b) + o); return b; }
struct Cursor {
  const char *p;
  Cursor &operator+=(long n) { p += n; return *this; }
  operator const char *&() { return p; }
  operator const char *() const { return p; }
};
int main() {
  const char s[] = "abcd";
  Cursor c{s};
  c += 2;
  if (*c.p != 'c') return 1;
  Builtin b = Builtin::a;
  b += 2;
  if (b != Builtin::c) return 2;
  return 0;
}
