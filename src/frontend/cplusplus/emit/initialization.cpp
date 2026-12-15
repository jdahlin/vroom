/* initialization.cpp: initialization: of an object from its initializer, temporaries, full-expressions, references, initializer lists (emit-internal.h) */
#include <array>
#include "emit-internal.h"

namespace cplusplus::emission
{

/* the object _ZGR<static_owner>_ of type t
   ([abi:mangling-special-temporaries]), weak where static_owner's copies
   link as one */
uint32_t CEmitter::reference_temporary_symbol(cc::AstQualifiedType t,
                                              TokenIndex at)
{
    OwnedBuffer zgr;
    if (!abi().reference_temporary(static_owner, static_temporaries, zgr.get()))
        return fail("an entity whose symbol is not mangled", at);
    static_temporaries++;
    OwnedBuffer written;
    if (target_id == pp::PpDarwin)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), zgr.data(), zgr.size());
    EntityIndex named = enclosing_function(static_owner);
    if (!named)
        named = static_owner;
    int storage = cc::AstStorageNone;
    uint32_t linked = 0;
    symbol_linkage(named, storage, linked);
    uint32_t flags = cc::AstSymbolFlagAddressTaken;
    if (linked & cc::AstSymbolFlagWeak)
        flags |= cc::AstSymbolFlagGlobal | cc::AstSymbolFlagWeak |
                 cc::AstSymbolFlagComdat;
    else
        storage = cc::AstStorageStatic;
    /* [class.temporary]/6: it has the reference's storage duration */
    if (analysis.entity_table[static_owner].c11_thread_local)
        flags |= cc::AstSymbolFlagThread;
    bool weak = flags & cc::AstSymbolFlagWeak;
    uint32_t depth = 1;
    if (weak)
        depth = 0;
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolVariable, zgr.data(),
                                        zgr.size(), t, storage, flags, depth);
    if (weak)
        cc::ast_builder_toplevel(c, s);
    cc::ast_builder_symbol_assembler_name(c, s, written.data(), written.size());
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    if (weak)
    /* (a weak definition has a value: zero until initialized) */
    {
        OwnedArray<uint8_t> zeros;
        zeros.resize(cc::ast_builder_type_size(c, t));
        for (uint8_t &b : zeros)
            b = 0;
        cc::ast_builder_symbol_raw_data(c, s, zeros.data(), zeros.size());
    }
    cc::ast_builder_symbol_keep(c, s);
    return s;
}

EntityIndex CEmitter::element_destructor(QualifiedType type,
                                         QualifiedType &element) const
{
    return analysis.element_destructor(type, element);
}

/* the data of the extended temporary s: the prvalue's bytes, else the
   evaluator's tree of its value */
bool CEmitter::temporary_data(uint32_t s, EntityIndex e, QualifiedType type,
                              SemanticIndex prvalue)
{
    RawObject raw;
    RawObjectBuilder builder(analysis, constants, vtable_layout,
                             member_function_adj_shift(), evaluator,
                             PP_IS_X86_64(target_id),
                             tokens.files.behavior.microsoft_abi);
    bool bytes = builder.build(type, prvalue, true, raw);
    SemanticIndex tree;
    if (!bytes && evaluator.constant_tree(type, prvalue, e, tree)) {
        raw = RawObject();
        bytes = builder.build(type, tree, true, raw);
    }
    return bytes && raw_data_set(s, raw);
}

/* ... the temporary of a member access bound (LitType{}.value): the whole
   as data, the reference's value the member's address */
CEmitter::DataAddress CEmitter::extended_member_data(EntityIndex e,
                                                     SemanticIndex binding,
                                                     SemanticIndex whole)
{
    const SemanticNode &n = node(binding);
    const SemanticNode &bound = node(whole);
    cc::AstQualifiedType t =
        type(QualifiedType::make(bound.type.unqualified(), cv_none), n.at);
    for (const ExtendedTemporarySymbol &made : extended_temporaries)
        if (made.reference == e)
            return {.symbol = made.symbol, .addend = made.addend};
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    bool bytes = s && temporary_data(s, e, bound.type, whole);
    static_owner = {};
    static_root = {};
    if (!bytes)
        return {};
    /* the member accesses from the whole outward: their offsets add */
    int64_t offset = 0;
    for (SemanticIndex p = n.children()[0]; p != whole;
         p = node(p).children()[0]) {
        EntityIndex member = node(p).entity_b();
        if (is_reference(analysis.entity_table[member].type)) {
            fail("a reference member of an extended temporary", n.at);
            return {};
        }
        offset += static_cast<int64_t>(
            analysis.entity_table[member].details().offset);
    }
    extended_temporaries.append(
        {.reference = e, .symbol = s, .type = t, .addend = offset});
    return {.symbol = s, .addend = offset};
}

CEmitter::DataAddress CEmitter::extended_temporary_data(EntityIndex e,
                                                        SemanticIndex binding)
{
    const SemanticNode &n = node(binding);
    if (SemanticIndex whole = constants.temporary_of_member(
            n.as<SemanticNode::Kind::BindReference>().operand()))
        return extended_member_data(e, binding, whole);
    SemanticIndex prvalue = n.as<SemanticNode::Kind::BindReference>().operand(),
                  materialized = {};
    if (is_glvalue(node(n.as<SemanticNode::Kind::BindReference>().operand())))
        prvalue = constants.cast_temporary(
            n.as<SemanticNode::Kind::BindReference>().operand(), materialized);
    const SemanticNode &bound = node(prvalue);
    /* (the cast's type, of the first reference it was bound to) */
    QualifiedType referred = n.type;
    if (materialized)
        referred = node(materialized).type;
    const struct Type &rt = record(referred);
    if (rt.kind == Type::Kind::LvalueReference ||
        rt.kind == Type::Kind::RvalueReference ||
        rt.kind == Type::Kind::Pointer)
        referred = rt.operand;
    /* [dcl.stc]/8: a mutable subobject may be written through a const
       reference, so such a temporary is writable data */
    Qualifiers cv = referred.cv();
    if (has_mutable_subobject(analysis, bound.type))
        cv = {};
    cc::AstQualifiedType t =
        type(QualifiedType::make(bound.type.unqualified(), cv), n.at);
    for (const ExtendedTemporarySymbol &made : extended_temporaries)
        if (made.reference == e)
            return {.symbol = made.symbol, .addend = made.addend};
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    bool bytes = s && temporary_data(s, e, bound.type, prvalue);
    static_owner = {};
    static_root = {};
    if (!bytes)
        return {};
    extended_temporaries.append(
        {.reference = e, .symbol = s, .type = t, .addend = 0});
    return {.symbol = s, .addend = 0};
}

} // namespace cplusplus::emission
