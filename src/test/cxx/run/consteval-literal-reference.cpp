/* [lex.string]/9: a consteval constructor reading a string literal through a reference: its pointer is the same object each time (fmt's format strings) */
using size_t_ = decltype(sizeof 0);
struct sv { const char *p; size_t_ n; constexpr sv(const char *p, size_t_ n) : p(p), n(n) {} };
constexpr size_t_ count(const char *begin, const char *end) { return end - begin; }
struct chk { const char *b; constexpr chk(const char *b) : b(b) {} };
void mismatch(int); /* (not constexpr: a call fails the constant evaluation) */
constexpr void parse(sv s, chk c) { if (count(s.p, s.p + s.n) != s.n) mismatch(1); if (count(c.b, s.p + s.n) != s.n) mismatch(2); }
struct fs {
  sv str;
  template <size_t_ N> consteval fs(const char (&s)[N]) : str(s, N - 1) { parse(sv(s, N - 1), chk(s)); }
};
int use(fs f) { return (int)f.str.n; }
int main() { return use("v={}") == 4 ? 0 : 1; }
