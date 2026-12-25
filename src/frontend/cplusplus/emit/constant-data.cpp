/* constant-data.cpp: which variables hold constant data, the temporaries they extend and the thread wrappers (raw-object.cpp: the bytes) */
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/symbol-linkage.h"

namespace cplusplus
{

bool ConstantData::reference_type(QualifiedType t) const
{
    Type::Kind k = record(t).kind;
    return k == Type::Kind::LvalueReference || k == Type::Kind::RvalueReference;
}

ConstantData::Verdict &
ConstantData::remembered(OwnedArray<Verdict, EntityIndex> &of, EntityIndex e)
{
    for (size_t i = of.size(); i <= e.index(); i++)
        of.append(Verdict::Unknown);
    return of[e];
}

ConstantData::Verdict ConstantData::verdict(EntityIndex e,
                                            SemanticIndex definition)
{
    Verdict known = remembered(initializers, e);
    if (known != Verdict::Unknown)
        return known;
    return judged(initializers, e, analysis.entity_table[e].type, definition);
}

/* the verdict on e's object, remembered in of */
ConstantData::Verdict ConstantData::judged(OwnedArray<Verdict, EntityIndex> &of,
                                           EntityIndex e, QualifiedType object,
                                           SemanticIndex definition)
{
    remembered(of, e) = Verdict::Building;
    RawObject unused;
    const Verdict known = built(object, definition, e, unused);
    remembered(of, e) = known;
    return known;
}

SemanticIndex ConstantData::constant_reference_referent(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || !reference_type(x.type) ||
        !x.definition)
        return {};
    /* [basic.start.static]/3: a reference of static storage duration, bound
       to an object of static storage duration, is read as that object by
       another static initializer, as clang folds it (a reference is never
       rebound) */
    if ((!x.constexpr_ || x.usable != Constness::Constant) &&
        (x.automatic || x.c11_thread_local || x.nonstatic_member))
        return {};
    const SemanticNode &d = node(x.definition);
    if (d.kind != SemanticNode::Kind::BindReference ||
        verdict(e, x.definition) != Verdict::AsWritten)
        return {};
    return d.as<SemanticNode::Kind::BindReference>().operand();
}

bool ConstantData::constant_extended_temporary(EntityIndex e)
{
    const SemanticIndex binding = analysis.entity_table[e].definition;
    const SemanticNode &n = node(binding);
    if (n.kind != SemanticNode::Kind::BindReference)
        return false;
    const Verdict known = remembered(temporaries, e);
    /* (one that holds its own reference's address, or another's that holds
       this one's: the reference is not bound yet, [expr.const]/5.12) */
    if (known != Verdict::Unknown)
        return known != Verdict::RunTime && known != Verdict::Building;
    remembered(temporaries, e) = Verdict::RunTime;
    SemanticIndex of = n.as<SemanticNode::Kind::BindReference>().operand();
    if (!of)
        return false;
    SemanticIndex materialized = {};
    SemanticIndex prvalue = of;
    if (SemanticIndex whole = temporary_of_member(of))
        prvalue = whole;
    else if (is_glvalue(node(of)))
        prvalue = cast_temporary(of, materialized);
    if (!prvalue)
        return false;
    const QualifiedType type = node(prvalue).type;
    const struct Type &r = record(type);
    if (r.kind == Type::Kind::ClassType &&
        analysis.entity_table[r.entity].details().destructor)
        return false;
    QualifiedType element;
    if (r.kind == Type::Kind::Array &&
        analysis.emitted_destructor(type, element))
        return false;
    return judged(temporaries, e, type, prvalue) != Verdict::RunTime;
}

/* [class.temporary]/6: the prvalue a glvalue designates the temporary of
   through a cast to a reference ([expr.static.cast]/4: *(T *)&prvalue), or
   0; materialized: the address of it, whose type is the cast's */
SemanticIndex ConstantData::cast_temporary(SemanticIndex glvalue,
                                           SemanticIndex &materialized) const
{
    if (node(glvalue).kind != SemanticNode::Kind::Indirection)
        return {};
    SemanticIndex p =
        node(glvalue).as<SemanticNode::Kind::Indirection>().operand();
    for (;;) {
        const SemanticNode &x = node(p);
        if (x.kind == SemanticNode::Kind::Conversion &&
            record(x.type).kind == Type::Kind::Pointer) {
            SemanticIndex of = x.as<SemanticNode::Kind::Conversion>().operand();
            if (of) {
                p = of;
                continue;
            }
        }
        if (x.kind != SemanticNode::Kind::Address)
            return {};
        SemanticIndex taken = x.as<SemanticNode::Kind::Address>().operand();
        if (!taken)
            return {};
        if (node(taken).kind == SemanticNode::Kind::Indirection) {
            /* (a cast of a cast: (A &)(const A &)A{1}) */
            p = node(taken).as<SemanticNode::Kind::Indirection>().operand();
            continue;
        }
        if (is_glvalue(node(taken)))
            return {};
        materialized = p;
        return taken;
    }
}

/* [class.temporary]/6: the temporary a member access designates a
   subobject of (LitType{}.value, members of members): the prvalue, 0 when
   glvalue is no such access */
SemanticIndex ConstantData::temporary_of_member(SemanticIndex glvalue) const
{
    SemanticIndex p = glvalue;
    if (node(p).kind != SemanticNode::Kind::Member)
        return {};
    while (node(p).kind == SemanticNode::Kind::Member) {
        SemanticIndex object =
            node(p).as<SemanticNode::Kind::Member>().object();
        if (!object)
            break;
        p = object;
    }
    if (p == glvalue || is_glvalue(node(p)))
        return {};
    return p;
}

bool ConstantData::member_pointer_value(SemanticIndex n, EntityIndex &member,
                                        int64_t &adjustment) const
{
    adjustment = 0;
    for (;;) {
        const SemanticNode &x = node(n);
        if (x.kind == SemanticNode::Kind::MemberPointer) {
            member = x.entity_a();
            return true;
        }
        if (x.kind != SemanticNode::Kind::Conversion)
            return false;
        auto converted = x.as<SemanticNode::Kind::Conversion>();
        switch (x.conversion()) {
        case ConversionKind::NullMemberPointer:
            /* (a call's effects happen when the program runs) */
            member = {};
            return node(converted.operand()).evaluation == Constness::Constant;
        case ConversionKind::MemberPointerToDerived:
            adjustment += static_cast<int64_t>(converted.offset());
            break;
        case ConversionKind::MemberPointerToBase:
            adjustment -= static_cast<int64_t>(converted.offset());
            break;
        case ConversionKind::MemberPointerQualification:
            break;
        default:
            return false;
        }
        n = converted.operand();
    }
}

bool ConstantData::needs_thread_wrapper(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || !x.cxx_thread_local ||
        x.automatic || cplusplus::enclosing_function(analysis.entity_table, e))
        return false;
    QualifiedType object;
    bool destroyed = analysis.emitted_destructor(x.type, object).has_value();
    if (defined_elsewhere(analysis.declared_of(e)))
        /* another translation unit's: [dcl.constinit]/1 says it needs no
           code, unless it is destroyed */
        return destroyed || !x.constinit_;
    return destroyed || !static_initialized(e, x.definition);
}

bool ConstantData::exports_thread_wrapper(EntityIndex e, bool darwin)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || !x.cxx_thread_local ||
        defined_elsewhere(analysis.declared_of(e)) || x.automatic ||
        cplusplus::enclosing_function(analysis.entity_table, e) || darwin ||
        needs_thread_wrapper(e))
        return false;
    SymbolLinkage l = symbol_linkage_of(analysis.declared_of(e));
    return l.storage != SymbolStorage::Local &&
           (x.instantiation ||
            (!x.enclosing.is_global() &&
             analysis.entity_table[x.enclosing].instantiation) ||
            !l.linkonce);
}

} // namespace cplusplus
