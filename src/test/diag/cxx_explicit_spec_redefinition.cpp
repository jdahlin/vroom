/* [basic.def.odr]/1: an explicit specialization defined twice;
   [temp.explicit]/3: an explicit instantiation with inline from C++11 */
/* diag-flags: -std=c++11 */
/* diag-differs: clang words them "redefinition of 'f<int>'" and "explicit instantiation cannot be 'inline'" */
template <typename T> T f();
template <> int f() { return 0; }
template <> int f<int>() { return 1; }
template <typename T> void g() {}
template inline void g<int>();
template <typename T> struct A;
template <> struct A<int> {};
template <> struct A<int> {};
