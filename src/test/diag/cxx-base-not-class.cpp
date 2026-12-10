/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc's wording; reported at the base in the template */
template<typename T> struct D : public T {};
typedef int I;
struct E : I {};
D<int> d;
