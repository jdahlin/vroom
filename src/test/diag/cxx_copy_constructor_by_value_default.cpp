/* [class.copy.ctor]/5: a constructor whose first parameter is of type
   cv X, the rest with default arguments (CWG 26) */
/* diag-differs: clang words it "copy constructor must pass its first argument by reference" */
struct A { A(A, const A & = A()); };
