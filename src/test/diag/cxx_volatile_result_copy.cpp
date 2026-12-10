/* [class.copy.ctor]/7, [dcl.init]/17.6.3 before C++17: the volatile
   result of a conversion function is copied, and the implicit copy
   constructor binds no volatile object (CWG 59) */
/* diag-differs: clang words it "no viable constructor copying variable of type 'const volatile A'" */
/* diag-flags: -std=c++98 */
template<typename T> struct convert_to { operator T() const; };
struct A {};
A a1 = convert_to<A>();
A a4 = convert_to<const volatile A>();
