// An operand of && or || that is __builtin_expect(e, k), or its negation, gives its own branch the hint,
// as in C and in clang; the whole condition's says nothing of the others.
// ROW: none
// TARGETS: x64 a64
// FLAGS:
// COUNT: _Z6secondii: likely: 1
// COUNT: _Z6secondii: cold: 1
// COUNT: _Z5firstii: likely: 1
// COUNT: _Z6eitherii: likely: 1
// COUNT: _Z6unsaidii: likely: 0
void slow();
void second(int n, int m)
{
    if (m && !__builtin_expect(n > 3, 1))
        slow();
}
void first(int n, int m)
{
    if (__builtin_expect(n > 3, 1) && m)
        slow();
}
void either(int n, int m)
{
    if (m || __builtin_expect(n > 3, 0))
        slow();
}
void unsaid(int n, int m)
{
    if (m && n > 3)
        slow();
}
