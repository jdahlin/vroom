/*
 * back-end.cpp: BackEnd over the C front end's symbol table, the code
 * generator's unit today (frontend/c/ast-builder.h).  No C AST node is made:
 * a function's body is VIR, a variable's value bytes.
 */
#include "back-end.h"

#include <array>
#include <bit>

#include "common/bytes.h"

#include "frontend/c/ast-builder.h"
#include "frontend/c/cc.h"

namespace cplusplus::sema2
{

vir::Target BackEnd::target() const
{
    switch (cc::ast_builder_options(&unit)->target) {
    case pp::PpLinuxX8664:
    case pp::PpWin64:
        return vir::Target::X8664linux;
    case pp::PpDarwin:
        return vir::Target::A64Darwin;
    default:
        return vir::Target::A64Linux;
    }
}

bool BackEnd::windows() const
{
    return cc::ast_builder_options(&unit)->target == pp::PpWin64;
}

/* a defined symbol's storage and flags: global, or local to the object */
static void linkage(bool internal, int &storage, uint32_t &flags)
{
    storage = cc::AstStorageNone;
    flags = cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined;
    if (!internal)
        return;
    storage = cc::AstStorageStatic;
    flags = cc::AstSymbolFlagDefined;
}

Symbol BackEnd::defined_function(const char *name, size_t length, bool internal)
{
    int storage = 0;
    uint32_t flags = 0;
    linkage(internal, storage, flags);
    cc::AstQualifiedType type = cc::ast_builder_type_function(
        &unit, cc::ast_builder_type_basic(cc::AstTypeInt));
    uint32_t s = cc::ast_builder_symbol(&unit, cc::AstSymbolFunction, name,
                                        length, type, storage, flags, 0);
    cc::ast_builder_symbol_define(&unit, s);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Symbol BackEnd::declared_function(const char *name, size_t length)
{
    cc::AstQualifiedType type = cc::ast_builder_type_function(
        &unit, cc::ast_builder_type_basic(cc::AstTypeInt));
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolFunction, name, length, type, cc::AstStorageExtern,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed, 0);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

void BackEnd::function_body(Symbol function, const vir::Function &body,
                            const codegen::gen::NamedBlocks &named)
{
    cc::ast_builder_prebuilt_functions(&unit, target())
        ->add(function.reference(), &body, named);
}

/* the C AST's type of an object held in `scalar`: int, or a pointer (to
   void: only its size and alignment are read) */
static cc::AstQualifiedType object_type(cc::Context &unit,
                                        codegen::gen::Scalar scalar)
{
    if (scalar == codegen::gen::Scalar::Ptr)
        return cc::ast_builder_type_pointer(
            &unit, cc::ast_builder_type_basic(cc::AstTypeVoid));
    return cc::ast_builder_type_basic(cc::AstTypeInt);
}

Symbol BackEnd::static_local(const char *name, size_t length,
                             codegen::gen::Scalar scalar, int32_t value)
{
    Symbol s = defined_object(name, length, scalar, value, true);
    cc::ast_builder_symbol_keep(&unit, s.reference());
    return s;
}

Symbol BackEnd::declared_object(const char *name, size_t length,
                                codegen::gen::Scalar scalar)
{
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolVariable, name, length, object_type(unit, scalar),
        cc::AstStorageExtern, cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed,
        0);
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

Symbol BackEnd::defined_object(const char *name, size_t length,
                               codegen::gen::Scalar scalar, int32_t value,
                               bool internal)
{
    int storage = 0;
    uint32_t flags = 0;
    linkage(internal, storage, flags);
    uint32_t s =
        cc::ast_builder_symbol(&unit, cc::AstSymbolVariable, name, length,
                               object_type(unit, scalar), storage, flags, 0);
    /* (zero: no bytes, the object goes to .bss) */
    if (value) {
        /* the targets are little-endian */
        std::array<uint8_t, 4> bytes{};
        vbytes_store_u32(bytes.data(), std::bit_cast<uint32_t>(value));
        cc::ast_builder_symbol_raw_data(&unit, s, bytes.data(), bytes.size());
    }
    cc::ast_builder_toplevel(&unit, s);
    return Symbol(s);
}

} // namespace cplusplus::sema2
