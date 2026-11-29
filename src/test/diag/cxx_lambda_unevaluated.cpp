/* diag-flags: --target=x86_64-linux-gnu -std=c++17 */
/* [expr.prim.lambda]/2 (C++17): no lambda-expression in an unevaluated
   operand */
int a = sizeof([] { return 0; }());
decltype([] { return 1; }()) b;
