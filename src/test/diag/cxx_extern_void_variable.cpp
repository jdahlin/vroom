/* [impl.clang]: a variable declared with type void, not defined */
/* diag-differs: clang words it "variable has incomplete type 'void'" */
extern void v;
extern const void cv;
