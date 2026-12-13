/* initialization.cpp: initialization: of an object from its initializer, temporaries, full-expressions, references, initializer lists (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

Optional<const SemanticNode &>
CLowering::backing_array(SemanticIndex init) const
{
    const SemanticNode &x = node(init);
    if (x.kind != SemanticNode::Kind::InitializerList ||
        x.as<SemanticNode::Kind::InitializerList>().elements_count() != 2 ||
        record(x.type).kind != Type::Kind::ClassType)
        return none_value;
    /* (the initializer_list's pointer: its conversion is marked as a read
       of the array's compound literal) */
    const SemanticNode &first = node(analysis.semantics.nodes(
        x.as<SemanticNode::Kind::InitializerList>().elements_first())[0]);
    if (first.kind != SemanticNode::Kind::Conversion ||
        first.conversion() != ConversionKind::LvalueToRvalue ||
        node(first.as<SemanticNode::Kind::Conversion>().operand()).kind !=
            SemanticNode::Kind::CompoundLiteral)
        return none_value;
    return node(node(first.as<SemanticNode::Kind::Conversion>().operand())
                    .as<SemanticNode::Kind::CompoundLiteral>()
                    .initializer());
}

/* the object _ZGR<static_owner>_ of type t
   ([abi:mangling-special-temporaries]), weak where static_owner's copies
   link as one */
uint32_t CLowering::reference_temporary_symbol(cc::AstQualifiedType t,
                                               TokenIndex at)
{
    OwnedBuffer zgr;
    if (!itanium_reference_temporary_name(analysis, tokens.pp, static_owner,
                                          static_temporaries, zgr.get()))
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
        cc::ast_builder_symbol_body(c, s,
                                    make(cc::AstNodeZero, t, 0, 0, 0, 0, 0));
    cc::ast_builder_symbol_keep(c, s);
    return s;
}

EntityIndex CLowering::element_destructor(QualifiedType type,
                                          QualifiedType &element) const
{
    return analysis.element_destructor(type, element);
}

/* the data of the extended temporary s: the prvalue's bytes, else the
   evaluator's tree of its value */
bool CLowering::temporary_data(uint32_t s, EntityIndex e, QualifiedType type,
                               SemanticIndex prvalue)
{
    RawObject raw;
    RawObjectBuilder builder(analysis, constants, vtable_layout,
                             member_function_adj_shift(), evaluator,
                             PP_IS_X86_64(target_id));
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
uint32_t CLowering::extended_member_data(EntityIndex e, SemanticIndex binding,
                                         SemanticIndex whole)
{
    const SemanticNode &n = node(binding);
    const SemanticNode &bound = node(whole);
    cc::AstQualifiedType t =
        type(QualifiedType::make(bound.type.unqualified(), cv_none), n.at);
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    bool bytes = s && temporary_data(s, e, bound.type, whole);
    static_owner = {};
    static_root = {};
    if (!bytes)
        return 0;
    /* the member accesses from the whole outward */
    OwnedArray<SemanticIndex> accesses;
    for (SemanticIndex p = n.children()[0]; p != whole;
         p = node(p).children()[0])
        accesses.append(p);
    uint32_t object = c_variable(c, s, t);
    for (size_t i = accesses.size(); i-- > 0;) {
        object = member_access(node(accesses[i]), object);
        if (!object)
            return 0;
    }
    return address_of(object, type(n.type, n.at));
}

uint32_t CLowering::extended_temporary_data(EntityIndex e,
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
            return address_of(c_variable(c, made.symbol, made.type),
                              type(n.type, n.at));
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    bool bytes = s && temporary_data(s, e, bound.type, prvalue);
    static_owner = {};
    static_root = {};
    if (!bytes)
        return 0;
    extended_temporaries.append({.reference = e, .symbol = s, .type = t});
    return address_of(c_variable(c, s, t), type(n.type, n.at));
}

} // namespace cplusplus::lowering
