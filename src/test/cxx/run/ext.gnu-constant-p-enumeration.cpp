/* [ext:gnu_library_builtins] __builtin_constant_p of a scoped and an
   unscoped enumeration's value */
enum class Scoped { a, b };
enum Unscoped { c, d };
template <Scoped S> constexpr bool scoped = __builtin_constant_p(S);
static_assert(scoped<Scoped::b> && __builtin_constant_p(d));
int run_time;
int main()
{
    Scoped s = static_cast<Scoped>(run_time);
    asm volatile("" : "+r"(s));
    return __builtin_constant_p(s);
}
