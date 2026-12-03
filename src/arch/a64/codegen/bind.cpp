/* vcc code generator: reference logging and symbol bindings */
#include "../../../codegen/codegen-internal.h"

/* ---------------- bindings ---------------- */

VPRIV int regvar_reg(cc::Context *c, uint32_t s)
{
    const attrs *a = codegen_symbol_attributes(c, s);
    const char *n;

    if (c->syms[s].sc != cc::AST_STORAGE_REGISTER || !a->asmname)
        return -1;
    n = c->strs[a->asmname - 1].s;
    if (!strcmp(n, "sp"))
        return SP;
    if ((n[0] == 'x' || n[0] == 'w') && n[1] >= '0' && n[1] <= '9')
        return atoi(n + 1);
    return -1;
}
