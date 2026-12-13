/* vcc-flags: -std=c99 -pedantic-errors */
/* vcc-requires: hosted */
/* glibc's <stdio.h> declares vsnprintf with __gnuc_va_list: <stdarg.h> must define it in strict modes too */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int format(char *out, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out, 32, fmt, ap);
    va_end(ap);
    return n;
}

int main(void)
{
    char buf[32];
    return format(buf, "%d-%s", 42, "x") != 4 || strcmp(buf, "42-x");
}
