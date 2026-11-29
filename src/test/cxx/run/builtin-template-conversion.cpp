/* [expr.type.conv] on clang's builtin templates written directly as the
   simple-type-specifier: vcc refused __make_integer_seq<...>(). */
template <class T, T... I> struct seq { static constexpr int n = sizeof...(I); };
template <int... I> int sum(seq<int, I...>) { return (I + ... + 0); }
int f() { return sum(__make_integer_seq<seq, int, 4>()); }
int g() { return __make_integer_seq<seq, int, 4>::n; }
int h() { return sum(__make_integer_seq<seq, int, 4>{}); }
template <int N> int k() { return sum(__make_integer_seq<seq, int, N>()); }
int m() { return k<3>(); }
void n() { __make_integer_seq<seq, int, 4> x; (void)x; auto y = __make_integer_seq<seq, int, 2>(); (void)y; }
struct P { int a; };
int t() { return __type_pack_element<0, int>() + __type_pack_element<1, int, P>{5}.a + __type_pack_element<0, int>(7); }
int main() { n(); return !(f() == 6 && g() == 4 && h() == 6 && m() == 3 && t() == 12); }
