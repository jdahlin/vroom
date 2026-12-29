/*
 * symbol-access.c: codegen_symbol_needs_got: whether code must reach a symbol through the GOT.
 *
 * The answer follows clang's rules per target: on Darwin every symbol that may live in a dylib; on
 * Linux with -fPIC every preemptible symbol, with -fPIE the ones not defined here, hidden and
 * protected ones never; weak undefined symbols everywhere.  A wrong answer is a wrong relocation, so
 * change it against clang's output.  Called by the arm64 and x86-64 lowerings (x86-64's VIR path included).
 * On Windows the answer is sym_win64_indirect's: there is no GOT, but a pointer read first.
 */
#include "codegen-internal.h"
namespace codegen
{

/*
 * A symbol's ELF visibility (STV_*): its visibility attribute or #pragma GCC visibility, whose
 * "default" overrides -fvisibility=; else -fvisibility='s for a definition in this TU (a function
 * with a body, a defined or tentative variable), as clang: a declaration keeps STV_DEFAULT.
 * -fvisibility= is ELF's alone here (Darwin's .private_extern and COFF are not done).
 */
VPRIV int codegen_symbol_visibility(cc::Unit *c, uint32_t s)
{
    SymbolInfo y = SymbolInfo::of(c, s, false);
    const Attrs *a = codegen_symbol_attributes(c, s);

    if (a && a->visibility) {
        const char *v = c->strs[a->visibility - 1].s;

        if (!strcmp(v, "hidden"))
            return obj::StvHidden;
        if (!strcmp(v, "protected"))
            return obj::StvProtected;
        return obj::StvDefault;
    }
    if (!c->o->default_visibility || CODEGEN_IS_DARWIN(c) ||
        CODEGEN_IS_WINDOWS(c))
        return obj::StvDefault;
    /* (an alias is defined here) */
    if (a && a->alias)
        return c->o->default_visibility;
    if (!codegen::symbol_defined_here(y))
        return obj::StvDefault;
    return c->o->default_visibility;
}

VPRIV bool codegen_symbol_needs_got(cc::Unit *c, uint32_t ref)
{
    if (CODEGEN_REFERENCE_KIND(ref) == CodegenReferenceName)
        return CODEGEN_IS_DARWIN(c);
    if (CODEGEN_REFERENCE_KIND(ref) != CodegenReferenceSymbol)
        return false;
    if (CODEGEN_IS_WINDOWS(c))
        return sym_win64_indirect(c, ref) != 0;
    {
        SymbolInfo y = SymbolInfo::of(
            c, codegen_symbol_canonical(c, CODEGEN_REFERENCE_INDEX(ref)),
            false);

        if (CODEGEN_IS_DARWIN(c) && y.name_id &&
            y.storage != cc::AstStorageStatic &&
            (y.kind == cc::AstSymbolFunction ||
             y.kind == cc::AstSymbolVariable) &&
            (!codegen::symbol_defined_here(y) ||
             (y.flags & cc::AstSymbolFlagWeak)))
            return true; /* may live in a dylib: ld64 relaxes the GOT load when it does not */
        if (!CODEGEN_IS_DARWIN(c) && c->o->pic && y.name_id &&
            y.storage != cc::AstStorageStatic &&
            (y.kind == cc::AstSymbolFunction ||
             y.kind == cc::AstSymbolVariable)) {
            /* clang: -fPIC: every preemptible symbol; -fPIE: those not defined here.
			 * Hidden/protected ones are direct. */
            uint32_t s =
                codegen_symbol_canonical(c, CODEGEN_REFERENCE_INDEX(ref));
            const Attrs *a = codegen_symbol_attributes(c, s);

            /* (WebAssembly has no other way to a weak symbol that may stay
               undefined: a base's sum is never null) */
            if (codegen_symbol_visibility(c, s) != obj::StvDefault)
                return CODEGEN_IS_WASM(c) &&
                       (y.flags & cc::AstSymbolFlagWeak) &&
                       !(y.flags & cc::AstSymbolFlagDefined);
            if (c->o->pic == 2)
                return true;
            if (a && a->alias)
                return false; /* an alias or ifunc is defined here */
            if (!codegen::symbol_defined_here(y))
                return true;
        }
        return (y.flags & cc::AstSymbolFlagWeak) &&
               !(y.flags & cc::AstSymbolFlagDefined);
    }
}

/*
 * Windows x64 (MinGW, as clang): how code reaches a symbol.  WIN64_IMP: through __imp_NAME, the
 * import table's pointer (dllimport); WIN64_REFPTR: through .refptr.NAME, a pointer in a discard
 * COMDAT this TU emits (the tail) which the MinGW runtime's pseudo-relocations fill if the symbol
 * turns out to live in a DLL: an extern variable not defined here and not hidden, a weak undefined
 * function or variable; 0: directly, RIP-relative (definitions, functions).
 */
VPRIV int sym_win64_indirect(cc::Unit *c, uint32_t ref)
{
    uint32_t s = 0;
    SymbolInfo y{};
    const Attrs *a = nullptr;

    if (CODEGEN_REFERENCE_KIND(ref) != CodegenReferenceSymbol)
        return 0;
    s = codegen_symbol_canonical(c, CODEGEN_REFERENCE_INDEX(ref));
    y = SymbolInfo::of(c, s, false);
    a = codegen_symbol_attributes(c, s);
    if (!y.name_id || y.storage == cc::AstStorageStatic ||
        (y.kind != cc::AstSymbolFunction && y.kind != cc::AstSymbolVariable) ||
        (a && a->alias))
        return 0;
    if (a && a->dll == cc::CcDllimport)
        return Win64Imp;
    if ((y.flags & cc::AstSymbolFlagWeak) &&
        !(y.flags & cc::AstSymbolFlagDefined))
        return Win64Refptr;
    /* (MSVC's runtime has no pseudo-relocations: data of a DLL is declared
       dllimport) */
    if (c->o->microsoft_abi || y.kind == cc::AstSymbolFunction ||
        (y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
        return 0;
    if (a && a->visibility) {
        const char *v = c->strs[a->visibility - 1].s;

        if (!strcmp(v, "hidden") || !strcmp(v, "protected"))
            return 0;
    }
    return Win64Refptr;
}
} // namespace codegen
