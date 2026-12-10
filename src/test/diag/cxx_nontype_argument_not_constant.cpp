/* [temp.arg.nontype]/2: a non-type template argument known not to be a
   constant expression */
/* diag-differs: clang words it "is not an integral constant expression" */
/* diag-flags: -std=c++98 */
template<int N> struct A;
int f(int);
A<f(17)> *a10;
struct X { X(int, int); operator int() const; };
A<X(17, 42)> *a11;
A<3> *ok;
