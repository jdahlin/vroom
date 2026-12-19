//% flags -std=c++20
/* [temp.pre]/7: a class template shall not have the name of an enumerator of
   its scope, whichever is declared first */
/* diag-differs: clang words it "redefinition of 'a' as different kind of symbol" */
enum E { a };
template <class T> struct a {};
