/* C++03 [temp.arg.nontype]/1: a pointer parameter's argument names an
   object or function; a cast null pointer names none */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "non-type template argument does not refer to any declaration" */
template<int *> struct ptr {};
ptr<(int*)0> p1;
