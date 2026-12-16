/* constant-data.cpp: what the unit holds as constant data and which addresses the linker resolves, asked of the semantic tree alone */
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/symbol-linkage.h"

namespace cplusplus::codegen
{

bool ConstantData::reference_type(QualifiedType t) const
{
    Type::Kind k = record(t).kind;
    return k == Type::Kind::LvalueReference || k == Type::Kind::RvalueReference;
}

/* [conv.lval]/3.4: the value of a glvalue: "the value contained in the
   object indicated by the glvalue is the prvalue result".  C reads an
   lvalue where it is used as a value; a comma's or conditional's glvalue
   is read in each operand, and an assignment's value is the one stored */
bool ConstantData::folded_read(const SemanticNode &x) const
{
    /* (not x.evaluation: a glvalue naming an automatic variable is no
       constant expression, its read is [expr.const]/5.8) */
    return x.kind == SemanticNode::Kind::Entity &&
           !analysis.entity_table[x.entity_a()].type.cv().has(cv_volatile) &&
           analysis.entity_table[x.entity_a()].kind == Entity::Kind::Variable &&
           analysis.entity_table[x.entity_a()].usable == Constness::Constant &&
           /* (a reference's entity keeps no value of the object it is bound
              to, which may change: read through it) */
           !reference_type(analysis.entity_table[x.entity_a()].type) &&
           /* (a class object or a vector has no scalar value to fold: its
              definition is read) */
           record(x.type).kind != Type::Kind::ClassType &&
           !is_vector_kind(record(x.type).kind);
}

/* whether the glvalue n designates an object or function of static
   storage duration ([basic.stc.static]) at an address known before the
   program runs: a variable's, a function, a string literal, or a part of
   one at a constant place */
/* the glvalue a constexpr reference variable e is bound to, when it is an
   object of static storage duration (an address the linker resolves); 0
   otherwise */
SemanticIndex ConstantData::constant_reference_referent(EntityIndex e) const
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || !reference_type(x.type) ||
        !x.definition)
        return {};
    /* [basic.start.static]/3: a reference of static storage duration, bound
       to an object of static storage duration, is read as that object by
       another static initializer, as clang folds it (a reference is never
       rebound); the bound object is checked below */
    if ((!x.constexpr_ || x.usable != Constness::Constant) &&
        (x.automatic || x.c11_thread_local || x.nonstatic_member))
        return {};
    const SemanticNode &d = node(x.definition);
    if (d.kind != SemanticNode::Kind::BindReference)
        return {};
    SemanticIndex referent =
        d.as<SemanticNode::Kind::BindReference>().operand();
    if (!referent || !is_glvalue(node(referent)) || !static_lvalue(referent))
        return {};
    return referent;
}

bool ConstantData::static_lvalue(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    switch (x.kind) {
    case SemanticNode::Kind::StringLiteral:
        return true;
    case SemanticNode::Kind::Entity: {
        const Entity &e = analysis.entity_table[x.entity_a()];
        if (reference_type(e.type))
            return static_cast<bool>(
                       constant_reference_referent(x.entity_a())) ||
                   (e.kind == Entity::Kind::Variable && !e.automatic &&
                    !e.c11_thread_local && !e.nonstatic_member &&
                    e.definition && constant_extended_temporary(e.definition));
        /* (a thread's object has no address the linker resolves) */
        return e.kind == Entity::Kind::Function ||
               (e.kind == Entity::Kind::Variable && !e.automatic &&
                !e.nonstatic_member && !e.c11_thread_local);
    }
    case SemanticNode::Kind::Member:
        return static_lvalue(x.as<SemanticNode::Kind::Member>().object());
    /* [ext:gnu_complex] __real and __imag of a glvalue: a part of it */
    case SemanticNode::Kind::ComplexPart:
        return is_glvalue(
                   node(x.as<SemanticNode::Kind::ComplexPart>().operand())) &&
               static_lvalue(x.as<SemanticNode::Kind::ComplexPart>().operand());
    case SemanticNode::Kind::Subscript:
        return address_constant(x.as<SemanticNode::Kind::Subscript>().base()) &&
               constant_offset(x.as<SemanticNode::Kind::Subscript>().index());
    case SemanticNode::Kind::Indirection:
        return address_constant(
            x.as<SemanticNode::Kind::Indirection>().operand());
    /* [expr.cond]/4: a glvalue conditional whose condition is a constant
       designates one operand, known statically when both are */
    case SemanticNode::Kind::Conditional: {
        auto chosen = x.as<SemanticNode::Kind::Conditional>();
        return node(chosen.condition()).evaluation == Constness::Constant &&
               static_lvalue(chosen.when_true()) &&
               static_lvalue(chosen.when_false());
    }
    default:
        return false;
    }
}

/* the integer an address constant adds to an address ([expr.const]/11):
   a literal, or an expression constant_initializer folds (a const
   variable's read, its conversions and arithmetic) */
bool ConstantData::constant_offset(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    if (x.kind == SemanticNode::Kind::Constant)
        return true;
    return !address_constant(n) && constant_initializer(n);
}

/* [expr.const]/11: "a prvalue core constant expression of pointer type ...
   contains the address of an object with static storage duration, ... the
   address of a non-immediate function, or a null pointer value": an
   address the linker resolves */
bool ConstantData::address_constant(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    switch (x.kind) {
    case SemanticNode::Kind::LabelAddress:
        /* the linker resolves it ([ext:gnu_labels_as_values]) */
        return true;
    case SemanticNode::Kind::Address:
        return static_lvalue(x.as<SemanticNode::Kind::Address>().operand());
    case SemanticNode::Kind::Conversion: {
        SemanticIndex of = x.as<SemanticNode::Kind::Conversion>().operand();
        switch (x.conversion()) {
        case ConversionKind::ArrayToPointer:
        case ConversionKind::FunctionToPointer:
            return static_lvalue(of);
        case ConversionKind::LvalueToRvalue:
            if (node(of).kind == SemanticNode::Kind::Entity) {
                const Entity &e = analysis.entity_table[node(of).entity_a()];
                if (e.kind == Entity::Kind::Variable && e.constexpr_ &&
                    e.definition && address_constant(e.definition))
                    return true;
            }
            return false;
        case ConversionKind::Pointer:
        case ConversionKind::QualificationCast:
        case ConversionKind::PointerCast:
            return address_constant(of);
        /* a null pointer, or an integer as one (((S *)0)->m) */
        case ConversionKind::NullPointer:
        case ConversionKind::IntegralToPointer:
            return node(of).evaluation == Constness::Constant;
        case ConversionKind::DerivedToBase:
            /* a virtual base's offset is read from the virtual table */
            return !analysis.entity_table[x.entity_b()].virtual_base &&
                   address_constant(of);
        default:
            return false;
        }
    }
    case SemanticNode::Kind::Binary: {
        /* E1 + E2, E1 - E2 of a pointer and a constant integer */
        if (record(x.type).kind != Type::Kind::Pointer)
            return false;
        auto sum = x.as<SemanticNode::Kind::Binary>();
        const SemanticNode &a = node(sum.left());
        if (record(a.type).kind == Type::Kind::Pointer)
            return address_constant(sum.left()) && constant_offset(sum.right());
        return address_constant(sum.right()) && constant_offset(sum.left());
    }
    default:
        return false;
    }
}

/* whether an initializer is a constant C emits as data */
/* [expr.const]/11: arithmetic of a 128-bit integer type on constants
   whose value the analysis evaluated but does not keep in its 64 bits
   (libc++'s __pow10_128: __uint128_t(10000000000000000000) * 10): the
   initializer as written, which C folds as a constant expression too */
bool ConstantData::wide_constant_arithmetic(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    if (x.kind == SemanticNode::Kind::Constant)
        return true;
    const struct Type &t = record(x.type);
    if (t.kind != Type::Kind::Fundamental ||
        (t.fundamental != FundamentalType::Int128 &&
         t.fundamental != FundamentalType::UnsignedInt128) ||
        x.evaluation == Constness::NotConstant)
        return false;
    if (x.kind == SemanticNode::Kind::Conversion) {
        SemanticIndex of = x.as<SemanticNode::Kind::Conversion>().operand();
        return x.conversion() == ConversionKind::Integral &&
               (node(of).kind == SemanticNode::Kind::Constant ||
                wide_constant_arithmetic(of));
    }
    if (x.kind == SemanticNode::Kind::Unary)
        return wide_constant_arithmetic(
            x.as<SemanticNode::Kind::Unary>().operand());
    if (x.kind == SemanticNode::Kind::Binary) {
        auto binary = x.as<SemanticNode::Kind::Binary>();
        return wide_constant_arithmetic(binary.left()) &&
               wide_constant_arithmetic(binary.right());
    }
    return false;
}

bool ConstantData::constant_initializer(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    if (wide_constant_arithmetic(n) || null_offset_constant(n))
        return true;
    switch (x.kind) {
    case SemanticNode::Kind::Constant:
    case SemanticNode::Kind::Zero:
    case SemanticNode::Kind::StringLiteral:
        return true;
    case SemanticNode::Kind::InitializerList: {
        auto list = x.as<SemanticNode::Kind::InitializerList>();
        NodeList items = analysis.semantics.nodes(list.elements_first());
        for (uint32_t i = 0; i < list.elements_count(); i++)
            if (!constant_initializer(items[i]))
                return false;
        return true;
    }
    case SemanticNode::Kind::MemberPointer:
    /* [ext:clang_source_location] a number, or the address of data of
       its own (source_location) */
    case SemanticNode::Kind::SourceLocation:
        return true;
    case SemanticNode::Kind::Conversion: {
        SemanticIndex of = x.as<SemanticNode::Kind::Conversion>().operand();
        if (address_constant(n))
            return true;
        EntityIndex member = {};
        int64_t adjustment = 0;
        if (member_pointer_value(n, member, adjustment))
            return true;
        /* integer-to-pointer cast of a constant integer (e.g.
           reinterpret_cast<T*>(1)) or pointer-to-integer cast of an address
           constant (e.g. reinterpret_cast<uintptr_t>(&fn)) is emitted as
           constant data */
        if (record(x.type).kind == Type::Kind::Pointer && of &&
            node(of).evaluation == Constness::Constant &&
            record(node(of).type).kind == Type::Kind::Fundamental)
            return true;
        if (record(x.type).kind == Type::Kind::Fundamental && of &&
            address_constant(of))
            return true;
        /* a pointer converted to another pointer type ([conv.qual]) is
           constant data when what it converts is (a constant integer
           cast to a pointer, then to const) */
        if (record(x.type).kind == Type::Kind::Pointer && of &&
            record(node(of).type).kind == Type::Kind::Pointer &&
            (x.conversion() == ConversionKind::Pointer ||
             x.conversion() == ConversionKind::QualificationCast ||
             x.conversion() == ConversionKind::PointerCast) &&
            constant_initializer(of))
            return true;
        /* a read of a variable is code, unless read() folds it */
        return x.evaluation == Constness::Constant &&
               (x.conversion() != ConversionKind::LvalueToRvalue ||
                folded_read(node(of)));
    }
    case SemanticNode::Kind::BindReference:
        /* a reference bound to an object of static storage duration */
        return static_lvalue(
            x.as<SemanticNode::Kind::BindReference>().operand());
    default:
        return x.evaluation == Constness::Constant || address_constant(n);
    }
}

/* whether n is integer arithmetic on the distance between members of one
   object reached through a null pointer (the old offsetof), which C folds */
bool ConstantData::null_offset_constant(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    if (x.kind == SemanticNode::Kind::Conversion) {
        SemanticIndex of = x.as<SemanticNode::Kind::Conversion>().operand();
        if (x.conversion() == ConversionKind::PointerToIntegral)
            return null_based(of);
        return (x.conversion() == ConversionKind::Integral ||
                x.conversion() == ConversionKind::LvalueToRvalue) &&
               null_offset_constant(of);
    }
    if (x.kind != SemanticNode::Kind::Binary)
        return false;
    auto two = x.as<SemanticNode::Kind::Binary>();
    SemanticIndex l = two.left(), r = two.right();
    if (null_based(l) && null_based(r))
        return true;
    bool left = null_offset_constant(l), right = null_offset_constant(r);
    return (left || right) &&
           (left || node(l).evaluation == Constness::Constant) &&
           (right || node(r).evaluation == Constness::Constant);
}

/* whether pointer (or, under & and ->, lvalue) n is computed from a null
   pointer constant alone */
bool ConstantData::null_based(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    switch (x.kind) {
    case SemanticNode::Kind::Conversion: {
        SemanticIndex of = x.as<SemanticNode::Kind::Conversion>().operand();
        switch (x.conversion()) {
        case ConversionKind::NullPointer:
        case ConversionKind::IntegralToPointer:
            return node(of).evaluation == Constness::Constant;
        case ConversionKind::Pointer:
        case ConversionKind::PointerCast:
        case ConversionKind::QualificationCast:
            return null_based(of);
        default:
            return false;
        }
    }
    case SemanticNode::Kind::Address:
        return null_based(x.as<SemanticNode::Kind::Address>().operand());
    case SemanticNode::Kind::Indirection:
        return null_based(x.as<SemanticNode::Kind::Indirection>().operand());
    case SemanticNode::Kind::Member:
        return null_based(x.as<SemanticNode::Kind::Member>().object());
    default:
        return false;
    }
}

bool ConstantData::constant_extended_temporary(SemanticIndex binding) const
{
    const SemanticNode &n = node(binding);
    if (n.kind != SemanticNode::Kind::BindReference)
        return false;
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
    const SemanticNode &bound = node(prvalue);
    const struct Type &r = record(bound.type);
    if (r.kind == Type::Kind::ClassType &&
        analysis.entity_table[r.entity].details().destructor)
        return false;
    QualifiedType element;
    if (r.kind == Type::Kind::Array &&
        analysis.element_destructor(bound.type, element))
        return false;
    return constant_initializer(prvalue);
}

/* [basic.start.static]/2: a reference of static storage bound to a
   temporary whose initializer is constant data ([class.temporary]/6: the
   temporary is constant-initialized too); one with a destructor is
   registered at start-up, so not this */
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

/* ... the temporary _ZGR<name>_ as data, of the type the reference refers
   to (const where it is: read-only data, as clang), and the reference's
   value: its address */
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
                                        int64_t &adjustment,
                                        Optional<bool &> variable) const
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
            member = {};
            return true;
        case ConversionKind::LvalueToRvalue:
            /* a variable's value, for rereadable_member_pointer */
            if (variable &&
                node(converted.operand()).kind == SemanticNode::Kind::Entity)
                return *variable = true;
            return false;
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

bool ConstantData::needs_thread_wrapper(EntityIndex e) const
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || !x.cxx_thread_local ||
        x.automatic || cplusplus::enclosing_function(analysis.entity_table, e))
        return false;
    QualifiedType object;
    bool destroyed =
        analysis.element_destructor(x.type, object) != EntityIndex{};
    if (!x.defined)
        /* another translation unit's: [dcl.constinit]/1 says it needs no
           code, unless it is destroyed */
        return destroyed || !x.constinit_;
    return destroyed || (x.definition && !constant_initializer(x.definition));
}

bool ConstantData::exports_thread_wrapper(EntityIndex e, bool darwin) const
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || !x.cxx_thread_local || !x.defined ||
        x.automatic ||
        cplusplus::enclosing_function(analysis.entity_table, e) || darwin ||
        needs_thread_wrapper(e))
        return false;
    SymbolLinkage l = symbol_linkage_of(analysis, e);
    return l.storage != SymbolStorage::Local &&
           (x.instantiation ||
            (x.enclosing && analysis.entity_table[x.enclosing].instantiation) ||
            !l.linkonce);
}

} // namespace cplusplus::codegen
