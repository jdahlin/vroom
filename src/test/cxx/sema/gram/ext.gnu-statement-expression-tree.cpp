// [ext:gnu_statement_expressions] ({ ... }) is an expression in the semantic
// tree (-fcxx-dump=check-tree): as a return operand, an initializer and a
// discarded expression statement.
int g(int k) { return ({ int n = k; n + 1; }); }
int h(int k) { int r = ({ k * 2; }); return r; }
void d(int *x) { ({ *x; }); }
