/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording (clang: "explicit specialization of 'A<char>' after instantiation") */
template<typename T> struct A {};
template struct A<char>;
template<> struct A<char>;
