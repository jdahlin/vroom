/* diag-vxx-flags: --target=x86_64-linux-gnu -std=c++23 */
/* [impl.clang] -Wformat in C++: a printf format against its arguments */
extern "C" int printf(const char *, ...);
extern "C" int vprintf(const char *, __builtin_va_list);
extern "C" int snprintf(char *, unsigned long, const char *, ...);
enum Plain { plain };
enum class Scoped { scoped };
struct Point {
    int x;
};
struct Log {
    void operator()(const char *, ...) __attribute__((format(printf, 2, 3)));
    void write(const char *, ...) __attribute__((format(printf, 2, 3)));
    static void all(const char *, ...) __attribute__((format(printf, 1, 2)));
};
[[gnu::format(printf, 1, 2)]] void own(const char *, ...);
[[gnu::format(scanf, 1, 2)]] void reads(const char *, ...);
namespace other
{
int printf(const char *, ...);
}
template <class T> void each(T x)
{
    printf("%d\n", x);
}
const char *const constant = "%d\n";
constexpr char array[] = "%s\n";
char *variable;

void mismatched(Plain p, Scoped s, Point c, int &r, long &l, bool b,
                wchar_t *w, Log &log)
{
    printf("%s\n", p);
    printf("%d\n", s);
    printf("%d\n", c);
    printf("%s\n", r);
    printf("%d\n", l);
    printf("%d\n", nullptr);
    printf("%c\n", b);
    printf("%s\n", w);
    printf("%ls\n", w);
    printf(constant, 1.0);
    printf(array, 1);
    printf(variable);
    printf("%+5.2lu|%.3s\n", 1, 2);
    snprintf(variable, 4, "%d", "x");
    log("%d", 1.5);
    log.write("%d", 1.5);
    Log::all("%d", 1.5);
    own("%d %d", 1);
    own("%d", 1, 2);
    own("%y", 1);
    own("%*d", 1L, 2);
    own("%2$d %1$s", "a", 3.0);
    each(1.5);
    each(3);
}

void silent(int i, unsigned long n, const char *s, void *p)
{
    printf("%d %u %lu %zu %s %p %% %c %f\n", i, i, n, n, s, p, 'c', 1.0f);
    reads("%d", &i);
    other::printf("%d", 1.5);
    using type = decltype(printf("%d", 1.5));
}
[[gnu::format(printf, 1, 2)]] void forwards(const char *format, ...)
{
    printf(format);
    __builtin_va_list list;
    __builtin_va_start(list, format);
    vprintf(format, list);
    vprintf("%y", list);
    __builtin_va_end(list);
}
