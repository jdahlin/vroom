/* [dcl.meaning]/1: a member declaration qualified by its own class */
/* diag-differs: clang words it "extra qualification on member 'foo2'" */
class CLASS {
  void CLASS::foo2();
};
