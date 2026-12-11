/* the rule recheck of a rejected initializer stays manifestly
   constant-evaluated ([expr.const]), so it takes the branch that fails */
/* diag-differs: vcc names the declaration, clang the assertion's operand */
int runtime();
const int k = __builtin_is_constant_evaluated() ? runtime() : 42;
static_assert(k == 42, "");
