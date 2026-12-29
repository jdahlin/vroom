/* A call that only computes, and whose result nothing reads, goes.
 *
 * Why: simdjson's logger and its assertions take a std::string_view of a literal, and are empty
 * in a release build: each left a strlen behind, in every function they are inlined into.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: library: call
 * NO-MATCH: declared: call
 * NO-MATCH: from_noexcept: call
 * MATCH: other: may_print
 * MATCH: read: strlen
 */
extern "C" unsigned long strlen(const char *) noexcept;
extern "C" int strcmp(const char *, const char *) noexcept;
__attribute__((pure)) int looks_up(int);
__attribute__((const)) int computes(int);
int may_print(int);

struct Text {
    const char *data;
    unsigned long size;
    Text(const char *s) : data(s), size(strlen(s)) {}
};
static inline void log(Text, Text) {}

extern "C" void library(const char *a, const char *b)
{
    log(a, b);
    (void)strcmp(a, b);
}
extern "C" void declared(int x)
{
    (void)looks_up(x);
    (void)computes(x);
}
/* (an invoke: it would end in std::terminate) */
extern "C" void from_noexcept(int x) noexcept
{
    (void)looks_up(x);
}
extern "C" void other(int x)
{
    (void)may_print(x);
}
extern "C" unsigned long read(const char *a)
{
    return Text(a).size;
}
