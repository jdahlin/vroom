/* [temp.class.spec]/9.2: a partial specialization whose parameter is
   used only in non-deduced expressions is an error, and the template
   stays usable ([impl.clang] the specialization "will never be used") */
/* diag-differs: clang adds a note at the parameter */
template <int I, int J> struct A {};
template <int I> struct A<I + 5, I * 2> {};
template <int I> struct A<I, I> { typedef int type; };
A<1, 1>::type ok;
int x = undeclared;
