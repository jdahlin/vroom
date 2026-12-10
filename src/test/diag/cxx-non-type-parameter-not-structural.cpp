/* diag-flags: -x c++ -std=c++98 -Wno-c++11-extensions */
/* diag-differs: vcc's wording (clang: "a non-type template parameter cannot have type 'double' before C++20", "non-type template parameter has rvalue reference type") */
template<double d> class X;
template<int &&R> struct rval_ref;
template<int N> struct ok;
