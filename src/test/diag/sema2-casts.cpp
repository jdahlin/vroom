/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* sema2: casts of arithmetic types, as clang diagnoses them */
int f(double d, int i, int *p)
{
    (void)d;
    static_cast<void>(i);
    int a = (int)d + static_cast<int>(2.5) + int(d) + (char)i;
    bool b = (bool)p + static_cast<bool>(p);
    double e = double(i) / (float)3 + reinterpret_cast<int>(i);
    return a + b + (int)e + (unsigned char)(i);
}
int g1(int i) { return reinterpret_cast<unsigned>(i); }
long g2(int *p) { return static_cast<long>(p); }
void g3(int i) { reinterpret_cast<void>(i); }
int g4(double d) { return int(d, d); }
constexpr int k = (int)3.9 + static_cast<char>(300) + int(2.5);
constexpr int m = (int)1e10;
constexpr int m2 = 1e10;
int n = reinterpret_cast<int>(1.5);
void v = (void)0;
/* a cast to the operand's own type is no literal, so no null pointer
   constant ([conv.ptr]/1) */
int *identity_static = static_cast<int>(0);
int *identity_notation = (int)0;
int *identity_functional = int(0);
/* [expr.const]/5.15: no reinterpret_cast in a constant expression, even
   to the operand's own type */
constexpr int reinterpreted = reinterpret_cast<int>(1);
constexpr long reinterpreted_long = reinterpret_cast<long>(1L);
/* [conv.ptr]/1: "an integer literal with value zero": not false, not a
   character-literal; 0, (0), ((0)), 0L and 0x0u are */
int *from_false = false;
int *from_character = '\0';
int *from_wide_character = L'\0';
int *cast_false = static_cast<int *>(false);
int *cast_character = static_cast<int *>('\0');
int *zero = 0;
int *parenthesized_zero = (0);
int *twice_parenthesized_zero = ((0));
int *long_zero = 0L;
int *hexadecimal_zero = 0x0u;
int *cast_zero = static_cast<int *>(0);
int *notation_zero = (int *)0;
/* no arithmetic value but a null pointer constant becomes a pointer */
int *cast_one = static_cast<int *>(1);
int *cast_double = (int *)1.0;
int *reinterpret_double = reinterpret_cast<int *>(1.0);
