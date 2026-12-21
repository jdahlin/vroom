/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.inst]/2, [temp.expl.spec]/7: where completeness matters the
   specialization is instantiated, and a later explicit specialization is
   too late (the controls of sema2-completion-on-demand): an object
   definition, a trait that reads the definition */
template <class T> struct A {};
A<int> defined;
template <> struct A<int> { int x; };

template <class T> struct B { T b; };
static_assert(__is_trivially_copyable(B<int>));
template <> struct B<int> { int y; };
