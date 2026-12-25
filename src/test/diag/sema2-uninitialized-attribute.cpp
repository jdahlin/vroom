/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes] uninitialized: of a variable of static storage
   duration, ignored */
__attribute__((uninitialized)) int global;
void f()
{
    __attribute__((uninitialized)) static int local;
    __attribute__((uninitialized)) int automatic;
}
