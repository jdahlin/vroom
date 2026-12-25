/* diag-vxx-flags: -std=c++11  */
/* a declaration with a dynamic exception specification is one of a function
   that may throw; a definition would call std::unexpected */
void f() throw(int);
void f() throw(int) {}
static_assert(!noexcept(f()), "");
