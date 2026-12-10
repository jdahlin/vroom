/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording (clang: "function template partial specialization is not allowed") */
struct S {};
template<typename T> void operator+(S, T);
template<typename T> void operator+<T*>(S, T*) {}
