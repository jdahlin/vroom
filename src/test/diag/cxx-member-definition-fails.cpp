/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording; reported at the template's definition */
template<typename T> struct A {
  void g();
  void h();
};
template<typename T> void A<T>::g() { T::error; }
template<typename T> void A<T>::h() { T::error; }
void use() { A<int>().g(); }
