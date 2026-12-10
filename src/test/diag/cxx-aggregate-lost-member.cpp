/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording; no error at the initialization, as clang */
struct Incomplete;
struct A {
  Incomplete i;
};
A a[] = { 0 };
