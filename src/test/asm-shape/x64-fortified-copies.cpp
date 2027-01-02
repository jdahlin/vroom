/* _FORTIFY_SOURCE, which distributions turn on, makes each memcpy a call of
 * __memcpy_chk with the size of the object, -1 where it is not known: what
 * fits, or cannot be told, is the plain function, and a few bytes are moves.
 * In V8's elements.cc 4,145 such calls were left, none by clang.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * COUNT: _Z4copyPvPKv: call|jmp: 0
 * COUNT: _Z4movePvPKv: call|jmp: 0
 * COUNT: _Z4zeroPv: call|jmp: 0
 * COUNT: _Z4fillPvi: call|jmp: 0
 * COUNT: _Z4fitsPvPKv: call|jmp: 0
 * MATCH: _Z7unknownPvPKvm: jmp\tmemcpy
 * MATCH: _Z6stringPcPKc: jmp\tstrcpy
 * MATCH: _Z5boundPcPKc: jmp\tstrncat
 * MATCH: _Z9overflowsPvPKv: __memcpy_chk
 */
void copy(void *a, const void *b)
{
    __builtin___memcpy_chk(a, b, 8, __builtin_object_size(a, 0));
}
void move(void *a, const void *b)
{
    __builtin___memmove_chk(a, b, 12, __builtin_object_size(a, 0));
}
void zero(void *a)
{
    __builtin___memset_chk(a, 0, 24, __builtin_object_size(a, 0));
}
void fill(void *a, int byte)
{
    __builtin___memset_chk(a, byte, 7, __builtin_object_size(a, 0));
}
void fits(void *a, const void *b)
{
    __builtin___memcpy_chk(a, b, 16, 16);
}
void unknown(void *a, const void *b, unsigned long n)
{
    __builtin___memcpy_chk(a, b, n, __builtin_object_size(a, 0));
}
void overflows(void *a, const void *b)
{
    __builtin___memcpy_chk(a, b, 16, 8);
}
void string(char *a, const char *b)
{
    __builtin___strcpy_chk(a, b, __builtin_object_size(a, 1));
}
void bound(char *a, const char *b)
{
    __builtin___strncat_chk(a, b, 9, __builtin_object_size(a, 1));
}
