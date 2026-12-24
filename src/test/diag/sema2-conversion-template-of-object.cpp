/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.deduct.conv]: which conversion template a named conversion function is,
   by the object expression first */
struct X1 { template<typename T> operator T*() { return 0; }  template<typename T> operator T*() const;  template<typename T> operator const T*() const { return T::c; } };
template X1::operator const int*();
void g(X1 a) { a.operator const int*(); }
struct X2 { template<typename T> operator T*() { return 0; }  template<typename T> operator const T*() const { return T::c; } };
void g(X2 a) { a.operator const int*(); }
struct X3 { template<typename T> operator T*() { T x = 1; x = 17; }  template<typename T> operator const T*() const { return T::c; } };
void g(X3 a, X3 b) { a.operator const int*(); }
void h(X3 a) { a.operator const int*(); }
struct X4 { template<typename T> operator T*() { return 0; }  template<typename T> operator T*() const;  template<typename T> operator const T*() const { return T::c; } };
void g(X4 a) { a.operator const int*(); }
struct X5 { template<typename T> operator T*() { return 0; }  template<typename T> operator const T*() const { return T::c; } };
template X5::operator const int*();
void g(X5 a) { a.operator const int*(); }
