// [dcl.mptr] Example 1, part 2 (paragraph 2), work/spec/cxx-spec/dcl/dcl.mptr.md
// needs: P4 (X, declared in part 1, stays unparsed here)
// status: well-formed (as far as the example says)
void example() {
X obj;
// ...
obj.*pmi = 7;       // assign 7 to an integer member of obj
(obj.*pmf)(7);      // call a function member of obj with the argument 7
}
