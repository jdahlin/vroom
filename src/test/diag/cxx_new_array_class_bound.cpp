/* C++11 [expr.new]/6 before C++11: an array bound of class type, clang's
   extension under -pedantic (CWG 299, 313) */
/* diag-flags: -std=c++98 -pedantic */
/* diag-differs: clang words it "implicit conversion from array size expression of type 'S' to integral type 'int' is a C++11 extension" */
struct S { operator int(); };
int *p = new int[S()];
