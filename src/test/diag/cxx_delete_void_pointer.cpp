/* [expr.delete]/1: void is no object type; before C++26 clang warns
   (-Wdelete-incomplete) and frees the storage */
/* diag-differs: clang words it "cannot delete expression with pointer-to-'void' type 'void *'" */
void f(void *p) { delete p; }
