/* [temp.inst]/1, [temp.static]/1: a class template's static data member
   whose out-of-class definition is ill-formed for the specialization used */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "no viable conversion from 'int' to 'CannotInit'" */
template<typename T> struct X { static T value; };
template<typename T> T X<T>::value = 17;
struct CannotInit {};
CannotInit &f() { return X<CannotInit>::value; }
