/* [temp.arg]/2, [temp.arg.nontype]/1: a type-id given for a non-type
   template parameter is an error */
/* diag-differs: clang words it "must be an expression", "treated as function type" */
template<int N> struct A;
enum E { Enumerator = 17 };
A<0> *a0;
A<int()> *a1;
A<int> *a2;
A<E> *a5;
E e = Enumerator;
E bad = undeclared;
