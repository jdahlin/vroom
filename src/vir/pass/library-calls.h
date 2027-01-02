/*
 * The C library's functions, for the passes that know what a call does (unused-allocations) or
 * make one (fill-loops): from the unit's symbols in virtest, the compiler's host elsewhere.
 */
#pragma once
#include <array>
#include <string.h>

#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

struct NamedFunction {
    const char *name;
    vir::LibraryFunction function;
};

/* (the compiler's host tells which symbols are the library's; math_functions and rounding_functions
   have the others) */
inline constexpr auto named_functions = std::to_array<NamedFunction>({
    {.name = "strlen", .function = vir::LibraryFunction::Strlen},
    {.name = "strcpy", .function = vir::LibraryFunction::Strcpy},
    {.name = "strcmp", .function = vir::LibraryFunction::Strcmp},
    {.name = "malloc", .function = vir::LibraryFunction::Malloc},
    {.name = "calloc", .function = vir::LibraryFunction::Calloc},
    {.name = "free", .function = vir::LibraryFunction::Free},
    {.name = "memset", .function = vir::LibraryFunction::Memset},
    {.name = "memcpy", .function = vir::LibraryFunction::Memcpy},
    {.name = "memmove", .function = vir::LibraryFunction::Memmove},
    {.name = "__memcpy_chk", .function = vir::LibraryFunction::MemcpyChecked},
    {.name = "__memmove_chk", .function = vir::LibraryFunction::MemmoveChecked},
    {.name = "__memset_chk", .function = vir::LibraryFunction::MemsetChecked},
    {.name = "__strcpy_chk", .function = vir::LibraryFunction::StrcpyChecked},
    {.name = "pow", .function = vir::LibraryFunction::Pow},
    {.name = "powf", .function = vir::LibraryFunction::Powf},
    {.name = "__powidf2", .function = vir::LibraryFunction::Powi},
    {.name = "__powisf2", .function = vir::LibraryFunction::Powif},
});

/* the library's function that `in` calls, None: it may be another */
inline vir::LibraryFunction library_function_called(const vir::Function *f,
                                                    const vir::PassContext *ctx,
                                                    const vir::Insn &in)
{
    if (vir::op_is_call(in.op) && (in.flags & vir::VirInsnFlagCallAllocation)) {
        if (in.type != vir::Type::Void)
            return vir::LibraryFunction::OperatorNew;
        return vir::LibraryFunction::OperatorDelete;
    }
    if (in.op != vir::Op::Call || (in.flags & vir::VirInsnFlagCallMusttail))
        return vir::LibraryFunction::None;
    const vir::Insn &callee = f->insns[in.a];
    if (callee.op != vir::Op::Symaddr || callee.b || callee.c)
        return vir::LibraryFunction::None;
    if (ctx->unit) {
        const char *name = ctx->unit->symbols[callee.a].name;
        return vir::library_function_find(name, strlen(name));
    }
    if (ctx->simplify_host)
        return ctx->simplify_host->library_function(ctx->simplify_host->host,
                                                    &callee);
    return vir::LibraryFunction::None;
}

/* call `in` depends on its operands alone: it is const, and has no argument of the kind whose bytes
   it reads in memory, which are others at another call */
inline bool is_const_of_operands(const vir::Function *f, const vir::Insn &in)
{
    const uint32_t *sig = &f->extra[in.b];

    if (!(in.flags & vir::VirInsnFlagCallConst))
        return false;
    for (uint32_t k = 0; k < vir::signature_group_count(sig[0]); k++)
        if (vir::group_kind(sig[3 + 2 * k]) == vir::VirGroupMem)
            return false;
    return true;
}

inline bool is_allocation(vir::LibraryFunction function)
{
    return function == vir::LibraryFunction::Malloc ||
           function == vir::LibraryFunction::Calloc ||
           function == vir::LibraryFunction::OperatorNew;
}

/* the symbol to call memset, memcpy or memmove by, NO_LIBRARY_SYMBOL: they may not be called here;
   `new_call`: in a call the pass writes the signature of */
inline uint32_t library_symbol(const vir::PassContext *ctx,
                               vir::LibraryFunction function, bool new_call)
{
    if (ctx->unit) {
        const auto &symbols = ctx->unit->symbols;
        for (const NamedFunction &known : named_functions)
            for (uint32_t s = 0; s < symbols.size(); s++)
                if (known.function == function &&
                    !strcmp(symbols[s].name, known.name))
                    return s;
    } else if (ctx->simplify_host) {
        return ctx->simplify_host->library_symbol(ctx->simplify_host->host,
                                                  function, new_call);
    }
    return vir::NO_LIBRARY_SYMBOL;
}

} // namespace vir
