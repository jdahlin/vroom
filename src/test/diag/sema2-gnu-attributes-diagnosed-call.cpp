/* diag-mode: -c */ /* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes] error and warning: a diagnostic of each call the
   optimizer leaves, not of the declaration or of a call never made */
__attribute__((error("never call this"))) void never();
[[gnu::warning("think twice")]] int twice(int);
void unused() { sizeof(twice(1)); }
void calls()
{
    never();
}
void more()
{
    if constexpr (sizeof(int) == 1)
        twice(1);
    (void)twice(2);
}
