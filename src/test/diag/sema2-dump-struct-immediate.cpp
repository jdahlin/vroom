/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_builtin_functions]: __builtin_dump_struct with an immediate
   printing function, whose calls are constant where the object is.  The lines
   are clang's. */
struct S {};
struct C { int value = 0; };
consteval void to(S &, const char *, ...) {}
consteval int plain(const char *, ...) { return 0; }
constexpr C global{};
void f(C *c)
{
    S s;
    __builtin_dump_struct(&global, to, s);
    __builtin_dump_struct(&global, plain);
    __builtin_dump_struct(c, plain);
}
