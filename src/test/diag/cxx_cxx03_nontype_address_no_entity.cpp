/* C++03 [temp.arg.nontype]/1: the argument of a pointer or reference
   parameter names an object or function */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "non-type template argument does not refer to any declaration" */
template<const char *> struct C {};
C<"baz"> c;
struct X { unsigned bitfield : 4; } x;
template<unsigned &r> struct Y {};
Y<x.bitfield> y;
