// -fvir-cxx=only: variadic calls ([expr.call]/12) and string literals built directly
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int snprintf(char *, unsigned long, const char *, ...);
extern "C" int strcmp(const char *, const char *);
static const char *name() { return __func__; }
int main() {
    char b[64];
    signed char c = -2; float f = 1.5f; long long l = 1ll << 40;
    snprintf(b, sizeof b, "%d %.1f %lld %s %d %d %d %d %d %d %d %g", c, f, l, name(), 1, 2, 3, 4, 5, 6, 7, 2.5);
    if (strcmp(b, "-2 1.5 1099511627776 name 1 2 3 4 5 6 7 2.5")) return 1;
    return L"ab"[1] == L'b' && u"xy"[2] == 0 ? 0 : 2;
}
