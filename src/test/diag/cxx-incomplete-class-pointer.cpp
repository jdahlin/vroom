/* diag-flags: -x c++ -std=c++11 */
/* diag-differs: vcc's wording and [dcl.init] */
template<typename T> struct Base;
template<typename T> struct Derived;
Base<int> *to_base(Derived<int> *p) { return p; }
