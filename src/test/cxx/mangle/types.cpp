/* [abi:mangling-type], [abi:mangling-builtin], [abi:mangle.qualified-type],
   [abi:mangle.function-type], [abi:mangle.array-type],
   [abi:mangle.pointer-to-member-type] */
void builtins(void *, wchar_t, bool, char, signed char, unsigned char, short,
              unsigned short, int, unsigned, long, unsigned long, long long,
              unsigned long long, __int128, unsigned __int128, float, double,
              long double, char32_t, char16_t, char8_t, decltype(nullptr))
{
}
void ellipsis(int, ...) {}
void empty() {}
void qualified(const int *, volatile int *, const volatile int *,
               int *__restrict, const int &, int &&)
{
}
void functions(void (*)(int), int (&)(char), void (*)(...))
{
}
struct S {
    int m;
    int f(int) const;
};
void members(int S::*, int (S::*)(int) const) {}
void arrays(int (*)[4], int (&)[2][3], char (*)[]) {}
/* a value-dependent bound: its expression (review on #1514) */
template <int N> int dependent_bound(int (*p)[N]) { return N; }
template <int N> int dependent_sum(int (*p)[N + 1]) { return N; }
int (*three)[3];
int (*five)[5];
int dependent_bounds() { return dependent_bound(three) + dependent_sum<4>(five); }
enum E { e1 };
enum class F : char { f1 };
void enums(E, F) {}
void float16(_Float16) {}
/* (referenced, not defined: a function of a _BitInt parameter is not built
   yet, and the test is about the symbol) */
void bitint(_BitInt(7), unsigned _BitInt(9));
void (*bitint_address)(_BitInt(7), unsigned _BitInt(9)) = bitint;
// MANGLE: _Z8builtinsPvwbcahstijlmxynofdeDiDsDuDn
// MANGLE: _Z8ellipsisiz
// MANGLE: _Z5emptyv
// MANGLE: _Z9qualifiedPKiPViPVKiPiRS_Oi
// MANGLE: _Z9functionsPFviERFicEPFvzE
// MANGLE: _Z7membersM1SiMS_KFiiE
// MANGLE: _Z6arraysPA4_iRA2_A3_iPA_c
// MANGLE: _Z15dependent_boundILi3EEiPAT__i
// MANGLE: _Z13dependent_sumILi4EEiPAplT_Li1E_i
// MANGLE: _Z5enums1E1F
// MANGLE: _Z7float16DF16_
// MANGLE: _Z6bitintDB7_DU9_
