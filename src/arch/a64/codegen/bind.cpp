/* vcc code generator: reference logging and symbol bindings */
#include "../../../codegen/codegen-internal.h"
namespace codegen
{

/* ---------------- bindings ---------------- */

VPRIV int regvar_reg(cc::Context *c, uint32_t s)
{
    const Attrs *a = codegen_symbol_attributes(c, s);
    const char *n = nullptr;

    if (c->syms[s].sc != cc::AstStorageRegister || !a->asmname)
        return -1;
    n = c->strs[a->asmname - 1].s;
    if (!strcmp(n, "sp"))
        return Sp;
    if ((n[0] == 'x' || n[0] == 'w') && n[1] >= '0' && n[1] <= '9')
        return atoi(n + 1);
    return -1;
}
} // namespace codegen
