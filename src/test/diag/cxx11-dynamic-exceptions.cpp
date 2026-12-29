/* diag-vxx-flags: -std=c++11  */
/* a declaration with a dynamic exception specification is one of a function
   that may throw */
void f() throw(int);
void f() throw(int) {}
static_assert(!noexcept(f()), "");
