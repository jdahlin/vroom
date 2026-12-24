/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.spec.auto]/4: a new-expression's auto is deduced from one expression */
auto *several = new auto(1, 2);
auto *braced = new auto{1, 2};
auto *none = new auto();
auto *one = new auto{1};
