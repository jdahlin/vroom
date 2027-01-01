/*
 * object.cpp: ObjectUnit (object.h) over the code generator's unit.
 */
module;

#include <stdint.h>
#include <string_view>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

vir::Target ObjectUnit::target() const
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

bool ObjectUnit::is_windows() const
{
    return cc::ast_builder_options(&unit)->target == pp::PpWin64;
}

bool ObjectUnit::verifies() const
{
    return cc::ast_builder_options(&unit)->vir_aid.verify;
}

/* the C type of every function: VIR has the signature */
static cc::AstQualifiedType function_type(cc::Unit &unit)
{
    return cc::ast_builder_type_function(
        &unit, cc::ast_builder_type_basic(cc::AstTypeKind::Void));
}

struct Linkage {
    cc::AstStorageClass storage = cc::AstStorageClass::Static;
    uint32_t flags = cc::AstSymbolFlagDefined;
};

static Linkage linkage_of(bool is_global)
{
    if (!is_global)
        return {};
    return {.storage = cc::AstStorageClass::None,
            .flags = cc::AstSymbolFlagGlobal | cc::AstSymbolFlagDefined};
}

Symbol ObjectUnit::define_function(const OwnedArray<char> &name, bool is_global)
{
    Linkage linkage = linkage_of(is_global);
    Symbol s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolKind::Function, name.data(), name.size(),
        function_type(unit), linkage.storage, linkage.flags, 0);
    cc::ast_builder_symbol_define(&unit, s);
    cc::ast_builder_toplevel(&unit, s);
    return s;
}

void ObjectUnit::define_declared(Symbol function)
{
    cc::ast_builder_symbol_make_static(&unit, function);
    cc::ast_builder_symbol_define(&unit, function);
}

void ObjectUnit::allow(Symbol function, const OwnedArray<char> &features)
{
    cc::ast_builder_symbol_target(&unit, function, features.data(),
                                  features.size());
}

static cc::AstQualifiedType instruction_type(cc::Unit &unit,
                                             InstructionType type)
{
    cc::AstTypeKind basic = cc::AstTypeKind::Int;
    switch (type.lane) {
    case codegen::gen::Scalar::I8:
        basic = cc::AstTypeKind::SignedChar;
        break;
    case codegen::gen::Scalar::Bool:
    case codegen::gen::Scalar::U8:
        basic = cc::AstTypeKind::UnsignedChar;
        break;
    case codegen::gen::Scalar::I16:
        basic = cc::AstTypeKind::Short;
        break;
    case codegen::gen::Scalar::U16:
        basic = cc::AstTypeKind::UnsignedShort;
        break;
    case codegen::gen::Scalar::U32:
        basic = cc::AstTypeKind::UnsignedInt;
        break;
    case codegen::gen::Scalar::I64:
        basic = cc::AstTypeKind::LongLong;
        break;
    case codegen::gen::Scalar::U64:
        basic = cc::AstTypeKind::UnsignedLongLong;
        break;
    case codegen::gen::Scalar::F32:
        basic = cc::AstTypeKind::Float;
        break;
    case codegen::gen::Scalar::F64:
        basic = cc::AstTypeKind::Double;
        break;
    default:
        break;
    }
    if (type.is_void)
        basic = cc::AstTypeKind::Void;
    cc::AstQualifiedType made = cc::ast_builder_type_basic(basic);
    if (type.lane == codegen::gen::Scalar::Ptr)
        made = cc::ast_builder_type_pointer(
            &unit, cc::ast_builder_type_basic(cc::AstTypeKind::Void));
    if (type.lanes)
        made = cc::ast_builder_type_vector(&unit, made, type.lanes);
    return made;
}

X86Stencil ObjectUnit::stencil(std::string_view name, InstructionType result,
                               const OwnedArray<InstructionOperand> &operands,
                               Symbol function)
{
    OwnedArray<char> spelling;
    for (const std::string_view part :
         {std::string_view("__builtin_ia32_"), name})
        for (const char c : part)
            spelling.push_back(c);
    OwnedArray<cc::AstBuilderOperand> given;
    for (const InstructionOperand &operand : operands)
        given.push_back({.type = instruction_type(unit, operand.type),
                         .constant = operand.is_constant,
                         .value = operand.value});
    X86Stencil made;
    made.record = cc::ast_builder_x86_operands_call(
        &unit, spelling.data(), spelling.size(), instruction_type(unit, result),
        given.data(), given.size());
    if (!made.record ||
        !codegen::x64_stencil_operands(&unit, made.record, &made.in_block))
        return {};
    made.op = codegen::x64_operator_of(&unit, made.record, function);
    return made;
}

VectorRegisters ObjectUnit::vector_registers(Symbol function)
{
    return {
        .bytes = cc::ast_builder_vector_bytes(&unit, function),
        .integer_bytes = cc::ast_builder_integer_vector_bytes(&unit, function),
        .has_byte_shuffle = cc::ast_builder_has_byte_shuffle(&unit, function)};
}

Symbol ObjectUnit::declare_function(const OwnedArray<char> &name, bool is_weak)
{
    uint32_t flags = cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed;
    if (is_weak)
        flags |= cc::AstSymbolFlagWeak;
    Symbol s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolKind::Function, name.data(), name.size(),
        function_type(unit), cc::AstStorageClass::Extern, flags, 0);
    cc::ast_builder_toplevel(&unit, s);
    return s;
}

void ObjectUnit::function_body(Symbol function, const vir::Function &body,
                               const codegen::gen::NamedBlocks &named)
{
    codegen::gen::PrebuiltFunctions *functions =
        codegen::codegen_prebuilt_functions(&unit, target());
    functions->reduce_note();
    functions->add(function, &body, named);
}

const vir::Function *ObjectUnit::function(Symbol symbol) const
{
    return codegen::codegen_prebuilt_functions(&unit, target())->find(symbol);
}

uint32_t ObjectUnit::assembly(std::string_view text, uint32_t results,
                              uint32_t reads, uint32_t label_count,
                              bool is_volatile)
{
    static constexpr std::string_view written = "=r", read = "r",
                                      clobber = "memory";
    OwnedArray<cc::AstBuilderAsmOperand> operands;
    const uint32_t type = cc::ast_builder_type_basic(cc::AstTypeKind::LongLong);
    for (uint32_t i = 0; i < results + reads; i++) {
        cc::AstBuilderAsmOperand made;
        made.constraint = {.text = read.data(), .length = read.size()};
        if (i < results)
            made.constraint = {.text = written.data(),
                               .length = written.size()};
        made.type = type;
        operands.push_back(made);
    }
    /* (the text has them by number) */
    OwnedArray<uint32_t> labels;
    for (uint32_t i = 0; i < label_count; i++)
        labels.push_back(0);
    const cc::AstBuilderAsmText memory{.text = clobber.data(),
                                       .length = clobber.size()};
    const uint32_t node = cc::ast_builder_asm(
        &unit, {.text = text.data(), .length = text.size()}, is_volatile, false,
        label_count != 0, operands.data(), results, operands.size(), &memory, 1,
        labels.data(), labels.size());
    return cc::ast_builder_ast(&unit)->nodes[node].a;
}

void ObjectUnit::file_assembly(std::string_view text)
{
    cc::ast_builder_file_asm(&unit,
                             {.text = text.data(), .length = text.size()});
}

void ObjectUnit::personality(Symbol function)
{
    cc::ast_builder_exceptions_ready_with(&unit, function);
}

bool ObjectUnit::data(Symbol symbol, cc::RawData &out) const
{
    return cc::ast_builder_data(&unit, symbol, &out);
}

std::string_view ObjectUnit::name(Symbol symbol) const
{
    if (const char *helper = codegen::gen::runtime_name(symbol))
        return helper;
    return cc::ast_builder_symbol_name(&unit, symbol);
}

Symbol ObjectUnit::string(List<uint8_t> text)
{
    OwnedArray<uint8_t> bytes;
    for (uint8_t b : text)
        bytes.push_back(b);
    bytes.push_back(0);
    return cc::ast_reference_string(cc::ast_builder_string_data(
        &unit, bytes.data(), bytes.size(), 1, lex::LexTokenString));
}

/* an object as the C symbol table holds it: an array of its bytes */
static cc::AstQualifiedType bytes_type(cc::Unit &unit, uint64_t size)
{
    return cc::ast_builder_type_array(
        &unit, cc::ast_builder_type_basic(cc::AstTypeKind::UnsignedChar), size,
        true);
}

Symbol ObjectUnit::define_data(const OwnedArray<char> &name,
                               const StaticData &data, uint32_t align,
                               bool is_global, bool is_constant)
{
    const Symbol s =
        begin_data(name, data.bytes.size(), align, is_global, is_constant);
    end_data(s, data, is_constant);
    return s;
}

Symbol ObjectUnit::begin_data(const OwnedArray<char> &name, uint64_t size,
                              uint32_t align, bool is_global, bool is_constant)
{
    Linkage linkage = linkage_of(is_global);
    cc::AstQualifiedType type = bytes_type(unit, size);
    if (is_constant)
        type =
            cc::ast_builder_type_qualified(&unit, type, cc::AstQualifierConst);
    Symbol s = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Variable,
                                      name.data(), name.size(), type,
                                      linkage.storage, linkage.flags, 0);
    cc::ast_builder_symbol_align(&unit, s, align);
    return s;
}

void ObjectUnit::end_data(Symbol s, const StaticData &data, bool is_constant)
{
    bool is_zero = data.addresses.empty() && !is_constant;
    for (uint8_t b : data.bytes)
        is_zero = is_zero && !b;
    if (!is_zero)
        cc::ast_builder_symbol_raw_data(
            &unit, s, data.bytes.data(), data.bytes.size(),
            data.addresses.data(), data.addresses.size());
    cc::ast_builder_toplevel(&unit, s);
}

Symbol ObjectUnit::declare_data(const OwnedArray<char> &name, uint64_t size,
                                uint32_t align)
{
    Symbol s = cc::ast_builder_symbol(
        &unit, cc::AstSymbolKind::Variable, name.data(), name.size(),
        bytes_type(unit, size), cc::AstStorageClass::Extern,
        cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed, 0);
    cc::ast_builder_symbol_align(&unit, s, align);
    cc::ast_builder_toplevel(&unit, s);
    return s;
}

void ObjectUnit::place(Symbol s, std::string_view section, bool is_weak,
                       bool is_kept)
{
    if (!section.empty())
        cc::ast_builder_symbol_section(&unit, s, section.data(),
                                       section.size());
    if (is_weak)
        cc::ast_builder_symbol_flags_add(&unit, s, cc::AstSymbolFlagWeak);
    if (is_kept) {
        cc::ast_builder_symbol_keep(&unit, s);
        cc::ast_builder_symbol_attribute_flags_add(&unit, s,
                                                   cc::CcAttributeFlagUsed);
    }
}

void ObjectUnit::align(Symbol s, uint32_t bytes)
{
    cc::ast_builder_symbol_align(&unit, s, bytes);
}

void ObjectUnit::make_thread(Symbol s)
{
    cc::ast_builder_symbol_flags_add(&unit, s, cc::AstSymbolFlagThread);
}

/* (FunctionBuilder::thread_address's: local-exec, initial-exec, general
   dynamic) */
int ObjectUnit::thread_model(bool is_defined) const
{
    if (cc::ast_builder_options(&unit)->pic == 2)
        return 2;
    if (is_defined)
        return 0;
    return 1;
}

} // namespace rust

} // extern "C++"
