/* coff-weak.cpp's weak definitions, in C */
__attribute__((weak)) int weak_function(int a) { return a + 1; }
__attribute__((weak)) int weak_variable = 3;
__attribute__((weak)) int weak_zero;
inline int inline_function(int a) { return a + 2; }
int uses(void)
{
    return weak_function(1) + weak_variable + weak_zero + inline_function(1);
}
