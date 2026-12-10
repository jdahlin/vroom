/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc reports the instantiation at each use in the declaration */
template<typename T> struct A { typedef typename T::type type; typedef struct T::type foo; };
struct C { typedef struct {} type; };
A<C>::type m;
