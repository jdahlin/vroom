/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [diff.cpp14.except]/1 */
void g() throw(int, char);
void g2() throw();
template<class...T> void g3() throw(T...);
struct S { void m() throw(int); };
