/* A GNU extern inline function (glibc's <ctype.h> islower when optimizing)
   is a declaration in this object, as clang's available_externally: its
   visibility stays default under -fvisibility=, and under -fPIE and -fPIC
   its address goes through the GOT.  vcc took it PC-relative as if defined
   here, and its address in a PIE pointed at nothing. */
extern int lower(int);
extern __inline __attribute__((__gnu_inline__)) int lower(int c)
{
    return c >= 'a' && c <= 'z';
}
void *address(void) { return (void *)&lower; }
int call(int c) { return lower(c); }
