/* [temp.decls]/1: a function template has no partial specialization;
   [impl.clang] the declaration is dropped and the template stays usable */
/* diag-differs: clang words it "function template partial specialization is not allowed" */
template<typename T> void f();
template<typename T> void f<T*>() {}
template<> void f<int>() {}
int x = undeclared;
