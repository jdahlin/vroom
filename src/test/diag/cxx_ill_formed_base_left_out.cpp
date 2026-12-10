/* [temp.inst]: a base whose instantiation is ill-formed is reported once,
   and the class is defined without it ([impl.clang] as clang does): the
   class and its later uses are analysed */
/* diag-differs: clang notes the instantiation where vcc reports it */
template<typename T> struct C { typedef typename T::type type; };
struct D : C<int> { int x; };
D d;
int f(D &e) { return e.x; }
int g = undeclared;
