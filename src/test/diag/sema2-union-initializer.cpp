/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.init.aggr]/19, a union initialized by more than one
   element (clang's message) */
union U { int i; char c; };
U u = {1, 2};
union E {};
E e = {1};
