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

Symbol BackEnd::defined_function(const char *name, size_t length)
{
    cc::AstQualifiedType type = cc::ast_builder_type_function(
        &unit, cc::ast_builder_type_basic(cc::AstTypeInt));
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolFunction, name, length, type, cc::AstStorageNone,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined, 0);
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

Symbol BackEnd::defined_int(const char *name, size_t length, int32_t value)
{
    uint32_t s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolVariable, name, length,
        cc::ast_builder_type_basic(cc::AstTypeInt), cc::AstStorageNone,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined, 0);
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
