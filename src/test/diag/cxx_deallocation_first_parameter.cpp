/* [basic.stc.dynamic.deallocation]/2: a deallocation function's first
   parameter is of type void* */
/* diag-flags: -std=c++98 */
/* diag-differs: clang words it "1st parameter of 'operator delete' must have type 'void *'" */
struct X {
  void operator delete(X *);
};
