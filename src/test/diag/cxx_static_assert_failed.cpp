// [dcl.pre]: the message is in the diagnostic, at the expression
/* diag-differs: vcc has no note with the operands' values */
static_assert(sizeof(int) == 2, "int is two bytes");
