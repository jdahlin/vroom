/*
 * unary-expression.cpp: [expr.unary] Unary expressions, with [expr.unary.op],
 * [expr.pre.incr], [expr.sizeof], [expr.alignof] and [expr.unary.noexcept],
 * which are alternatives of the one production or a production of one line.
 *
 *     unary-expression:
 *         postfix-expression
 *         unary-operator cast-expression
 *         ++ cast-expression
 *         -- cast-expression
 *         await-expression
 *         sizeof unary-expression
 *         sizeof ( type-id )
 *         sizeof ... ( identifier )
 *         alignof ( type-id )
 *         noexcept-expression
 *         new-expression
 *         delete-expression
 *
 *     unary-operator: one of
 *         * & + - ! ~
 */
#include <algorithm>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

bool SemanticAnalysis::x86_64_target() const
{
    return tokens.files.behavior.x86_64;
}

uint64_t SemanticAnalysis::pointer_size() const
{
    return tokens.files.behavior.pointer_width / 8;
}

/* [expr.sizeof]/5 and [expr.add]/5: LLP64 uses long long for both
   size_t and ptrdiff_t, while LP64 uses long. */
FundamentalType SemanticAnalysis::size_fundamental_type() const
{
    const auto &b = tokens.files.behavior;
    if (b.pointer_width > b.long_width)
        return FundamentalType::UnsignedLongLongInt;
    return FundamentalType::UnsignedLongInt;
}

FundamentalType SemanticAnalysis::ptrdiff_fundamental_type() const
{
    const auto &b = tokens.files.behavior;
    if (b.pointer_width > b.long_width)
        return FundamentalType::LongLongInt;
    return FundamentalType::LongInt;
}

/* the size in bytes of an object of type t on the target (aarch64 Linux,
   LP64), 0 if t is not a complete object type analysis knows the size of */
bool SemanticAnalysis::no_bytes_type(QualifiedType t) const
{
    while (type_table[t.unqualified()].kind == Type::Kind::Array &&
           type_table[t.unqualified()].bound_known)
        t = type_table[t.unqualified()].operand;
    const struct Type &record = type_table[t.unqualified()];
    return record.kind == Type::Kind::ClassType &&
           entity_table[record.entity].no_bytes;
}

uint64_t SemanticAnalysis::size_of_type(QualifiedType t) const
{
    /* ([expr.sizeof] requires the referenced type complete, a reference
       member's layout does not: -fcxx-prefix-checked) */
    with_value(
        querying,
        querying +
            (type_table[t.unqualified()].kind == Type::Kind::LvalueReference ||
             type_table[t.unqualified()].kind == Type::Kind::RvalueReference),
        [&] { return require_complete(t); });
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    const struct Type record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::Fundamental:
        switch (record.fundamental) {
        case FundamentalType::Bool:
            return 1;
        case FundamentalType::Float:
            return 4;
        case FundamentalType::Double:
            return 8;
        case FundamentalType::LongDouble:
            /* binary128 (aarch64), and x87's 80 bits padded to 16 bytes
               (x86-64); 8 where it is a double (Darwin) */
            if (b.long_double_fraction_bits == 52)
                return 8;
            return 16;
        case FundamentalType::Float128:
            return 16;
        case FundamentalType::Float16:
        case FundamentalType::Bfloat16:
            return 2;
        case FundamentalType::StdNullptrT:
            return b.pointer_width / 8;
        case FundamentalType::BuiltinVaList:
            if (b.va_list_is_pointer)
                return b.pointer_width / 8;
            return 32;
        case FundamentalType::BuiltinVaListTag:
            return 24;
        default:
            if (fundamental_type_is_integral(record.fundamental))
                return fundamental_type_width(b, record.fundamental) / 8;
            return 0;
        }
    case Type::Kind::Pointer:
    case Type::Kind::BlockPointer:
        return b.pointer_width / 8;
    case Type::Kind::PointerToMember:
        /* [abi:data-member-pointers]: "The basic ABI properties of data
           member pointer types are those of ptrdiff_t."
           [abi:member-function-pointers]: "the basic ABI properties of
           member function pointer types are those of the following class
           ... struct { fnptr_t ptr; ptrdiff_t adj; };" */
        if (b.microsoft_abi) {
            /* [msvc.layout.memptr] by the class's inheritance model */
            uint64_t size = 0;
            uint32_t alignment = 1;
            if (microsoft_member_pointer_layout(t, size, alignment))
                return size;
        }
        if (type_table[record.operand.unqualified()].kind ==
            Type::Kind::Function)
            return 2 * (b.pointer_width / 8);
        return b.pointer_width / 8;
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        /* (the referenced type need not be complete here) */
        return with_value(querying, querying + 1,
                          [&] { return size_of_type(record.operand); });
    case Type::Kind::Atomic:
        return atomic_layout(record.operand, false);
    case Type::Kind::Complex:
        /* [ext:gnu_complex] struct { T re, im; } */
        return 2 * size_of_type(record.operand);
    case Type::Kind::BitInt:
        return bit_int_layout(record.bound, false);
    case Type::Kind::Matrix:
        return matrix_layout(record, false);
    case Type::Kind::ExtVector:
        return ext_vector_layout(record, false);
    case Type::Kind::Vector:
        return vector_layout(record, false);
    case Type::Kind::Array:
        if (!record.bound_known || record.variable_bound)
            return 0;
        return record.bound * size_of_type(record.operand);
    case Type::Kind::ClassType:
        /* [class.mem]/6: 0 until the class is complete */
        return entity_table[record.entity].object_size();
    case Type::Kind::Enumeration: {
        /* [dcl.enum]/8 and [abi:layout]: the underlying type's */
        FundamentalType u = as_enumeration(t)->underlying();
        if (u == FundamentalType::None)
            return 0;
        /* (bool's width is its one value bit, its size one byte) */
        if (u == FundamentalType::Bool)
            return 1;
        return fundamental_type_width(b, u) / 8;
    }
    default:
        return 0;
    }
}

/* [ext:clang_vla] */
bool SemanticAnalysis::variable_length_array(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    return r.kind == Type::Kind::Array && r.variable_bound;
}

bool SemanticAnalysis::has_variable_bound(QualifiedType t) const
{
    for (;;) {
        const struct Type &r = type_table[t.unqualified()];
        switch (r.kind) {
        case Type::Kind::Array:
            if (r.variable_bound)
                return true;
            t = r.operand;
            continue;
        case Type::Kind::Pointer:
        case Type::Kind::LvalueReference:
        case Type::Kind::RvalueReference:
        case Type::Kind::BlockPointer:
        case Type::Kind::PointerToMember:
        case Type::Kind::Atomic:
        case Type::Kind::Complex:
            t = r.operand;
            continue;
        case Type::Kind::Function: {
            CheckedSpan<const QualifiedType> p =
                type_table.parameters(t.unqualified());
            for (uint32_t i = 0; i < r.parameter_count; i++)
                if (!parameter_repeats(p, i) && has_variable_bound(p[i]))
                    return true;
            t = r.operand;
            continue;
        }
        default:
            return false;
        }
    }
}

uint64_t power_of_two_at_least(uint64_t n)
{
    uint64_t p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

/* [ext:clang_atomic] [impl.clang] _Atomic(T)'s size, or alignment: a T
   of up to 16 bytes is widened to the next power of two, aligned to it
   (C11's atomic types as clang lays them out) */
uint64_t SemanticAnalysis::atomic_layout(QualifiedType value,
                                         bool alignment) const
{
    uint64_t size = size_of_type(value);
    if (!size || size > 16) {
        if (alignment)
            return alignment_of_type(value);
        return size;
    }
    return power_of_two_at_least(size);
}

uint64_t SemanticAnalysis::alignment_of_type(QualifiedType t) const
{
    require_complete(t);
    const struct Type record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::Atomic:
        return atomic_layout(record.operand, true);
    case Type::Kind::Complex:
        return alignment_of_type(record.operand);
    case Type::Kind::BitInt:
        return bit_int_layout(record.bound, true);
    case Type::Kind::Matrix:
        return matrix_layout(record, true);
    case Type::Kind::ExtVector:
        return ext_vector_layout(record, true);
    case Type::Kind::Vector:
        return vector_layout(record, true);
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        return with_value(querying, querying + 1,
                          [&] { return alignment_of_type(record.operand); });
    case Type::Kind::Array:
        return alignment_of_type(record.operand);
    case Type::Kind::ClassType:
        return entity_table[record.entity].details().alignment;
    case Type::Kind::PointerToMember:
        if (tokens.files.behavior.microsoft_abi) {
            uint64_t size = 0;
            uint32_t alignment = 1;
            if (microsoft_member_pointer_layout(t, size, alignment))
                return alignment;
        }
        /* (ptrdiff_t's, and the pair's: its members') */
        return tokens.files.behavior.pointer_width / 8;
    case Type::Kind::Fundamental:
        if (record.fundamental == FundamentalType::BuiltinVaList ||
            record.fundamental == FundamentalType::BuiltinVaListTag)
            return 8;
        return size_of_type(t);
    default:
        /* the fundamental types and pointers are aligned to their size on
           aarch64 (AAPCS64 5.1) */
        return size_of_type(t);
    }
}

/* whether the operand e of sizeof or alignof, ( qualified-id ), names a type:
   the parser takes the name of a member of a type it cannot look into for an
   expression's (parenthesized_type_id).  A dependent one needs typename
   ([temp.res]/3) */
bool SemanticAnalysis::parenthesized_type_name(SyntaxElement e,
                                               QualifiedType &type)
{
    if (instantiation_depth || !e.is(SyntaxKind::PrimaryExpression) ||
        e.size() != 3 ||
        !first_element(e.elements(1)).is(SyntaxKind::QualifiedId))
        return false;
    const QualifiedId id{SyntaxRef(first_element(e.elements(1)))};
    if (id.size() != 2 || !id.nested_name_specifier() || !id.identifier())
        return false;
    const Analysed<NominatedScope> scope =
        nested_name_specifier(id.nested_name_specifier());
    if (scope.result() != AnalysisResult::WellFormed)
        return false;
    const TokenIndex t = id.identifier().token();
    const LookupResult found =
        lookup_qualified(scope_at(scope.value().entity), tokens.identifier(t),
                         LookupFilter::Any);
    if (found.ambiguous || found.unknown || !found.entity)
        return false;
    const Entity &x = entity_table[found.entity.value()];
    if (x.kind != Entity::Kind::TypedefName &&
        x.kind != Entity::Kind::ClassType &&
        x.kind != Entity::Kind::Enumeration)
        return false;
    type = x.type;
    used(t, found.entity);
    return true;
}

/*
 * [expr.sizeof]/1: "The sizeof operator yields the number of bytes occupied
 * by a non-potentially-overlapping object of the type of its operand.  The
 * operand is either an expression, which is an unevaluated operand, or a
 * parenthesized type-id."  [expr.alignof]/1: "An alignof expression yields
 * the alignment requirement of its operand type."  [expr.sizeof]/5 and
 * [expr.alignof]/2: "The result ... is a prvalue of type std::size_t."
 */
AnalysisResult SemanticAnalysis::size_of(SyntaxRef n, bool alignment,
                                         ExpressionMeaning &m, bool data_size)
{
    QualifiedType operand;
    uint32_t typedef_alignment = 0;
    bool packed_member = false;
    if (n.size() == 4 && first_element(n.elements(2)).is(SyntaxKind::TypeId)) {
        placeholder_forbidden = "as the operand of sizeof or alignof";
        variable_type_id = true;
        VTRY(r, type_id(first_element(n.elements(2)), typedef_alignment)
                    .into(operand));
    } else if (n.size() == 2 &&
               parenthesized_type_name(first_element(n.elements(1)), operand)) {
        /* the type-id the parser could not tell from an expression */
    } else if (n.size() == 2) {
        /* [expr.sizeof]/3: "The lvalue-to-rvalue, array-to-pointer, and
           function-to-pointer standard conversions are not applied to the
           operand of sizeof."  [ext:gnu_alignof_expression] alignof of an
           expression is the alignment of its type */
        ExpressionMeaning e;
        /* [expr.sizeof]/1: "The operand is either an expression, which is
           an unevaluated operand ([expr.prop])" */
        unevaluated++;
        atomic_object_operand = true;
        unevaluated_operator++;
        AnalysisResult r = expression(first_element(n.elements(1)), e);
        unevaluated_operator--;
        unevaluated--;
        if (r != AnalysisResult::WellFormed)
            return r;
        /* [expr.sizeof]/1: "The sizeof operator shall not be applied to
           ... a glvalue that designates a bit-field." */
        if (e.bit_field_width) {
            if (alignment)
                return ill_formed(n,
                                  "the operand of alignof shall not be a "
                                  "glvalue that designates a bit-field",
                                  "expr.alignof");
            return ill_formed(n,
                              "the sizeof operator shall not be applied to a "
                              "glvalue that designates a bit-field",
                              "expr.sizeof");
        }
        operand = e.type;
        /* [ext:gnu_attributes] __alignof__ of a data member: the
           alignment of the member, which packed and aligned change */
        Optional<sema::Declared> field = {};
        if (alignment && e.node &&
            semantics[e.node].kind == SemanticNode::Kind::Member)
            field = semantics[e.node].declared_or_none_b();
        if (field &&
            entity_table[field.value()].kind == Entity::Kind::Variable &&
            entity_table[field.value()].nonstatic_member) {
            const Entity &f = entity_table[field.value()];
            bool packed = f.gnu_flags.has(GnuFlag::Packed);
            if (packed)
                typedef_alignment = 1;
            if (f.details().alignment)
                typedef_alignment = f.details().alignment;
            packed_member = packed;
        }
        /* [ext:gnu_attributes] __alignof__ of a variable named: its own
           alignment, which alignas and aligned give it ([dcl.align]) */
        if (alignment && e.node &&
            semantics[e.node].kind == SemanticNode::Kind::Entity) {
            const Optional<sema::Declared> v =
                semantics[e.node].declared_or_none_a();
            if (v && entity_table[v.value()].kind == Entity::Kind::Variable &&
                !entity_table[v.value()].nonstatic_member &&
                entity_table[v.value()].details().alignment)
                typedef_alignment = entity_table[v.value()].details().alignment;
        }
    } else if (!alignment && n.size() == 5 &&
               first_element(n.elements(1))
                   .is(PreprocessingOpOrPunc::Ellipsis) &&
               first_element(n.elements(3)).is_token() &&
               first_element(n.elements(3)).is_identifier()) {
        return pack_size(n, m);
    } else {
        VBUG("sizeof or alignof node of an unknown shape");
    }
    AnalysisResult r = sized_operand(n, alignment, operand);
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [ext:clang_vla] sizeof a variable length array: the bytes its bound
       made, read at run time (the bound was evaluated where the array was
       declared) */
    if (!alignment && !data_size) {
        QualifiedType t = operand;
        while (type_table[t.unqualified()].kind ==
                   Type::Kind::LvalueReference ||
               type_table[t.unqualified()].kind == Type::Kind::RvalueReference)
            t = type_table[t.unqualified()].operand;
        if (variable_length_array(t)) {
            m.type = QualifiedType::make(
                type_table.fundamental(size_fundamental_type()), cv_none);
            m.category = ValueCategory::Prvalue;
            m.evaluation = Constness::NotConstant;
            m.value = 0;
            m.beyond_integral_constant = true;
            const NodeOperands measured = {.computation = t};
            m.node = expression_node(SemanticNode::Kind::VariableSize, m,
                                     n.first_token(), 0, 0, 0, &measured);
            return AnalysisResult::WellFormed;
        }
    }
    uint64_t size = size_of_type(operand);
    if (data_size) {
        /* [ext:clang_datasizeof] a class's data size ([abi:layout]), the
           size of the rest */
        QualifiedType t = operand;
        while (type_table[t.unqualified()].kind ==
                   Type::Kind::LvalueReference ||
               type_table[t.unqualified()].kind == Type::Kind::RvalueReference)
            t = type_table[t.unqualified()].operand;
        const struct Type record = type_table[t.unqualified()];
        if (record.kind == Type::Kind::ClassType)
            size = entity_table[record.entity].details().data_size;
    }
    if (alignment) {
        size = alignment_of_type(operand);
        /* [ext:gnu_attributes] alignof of a typedef-name declared with
           aligned */
        if (typedef_alignment > size || packed_member)
            size = typedef_alignment;
    }
    m.type = QualifiedType::make(
        type_table.fundamental(size_fundamental_type()), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Constant;
    m.value = size;
    /* the operand is unevaluated ([expr.sizeof]/1): the constant alone */
    m.node = expression_node(SemanticNode::Kind::Constant, m, n.first_token());
    return AnalysisResult::WellFormed;
}

/*
 * [expr.sizeof]/4: "The identifier in a sizeof... expression shall name a
 * pack.  The sizeof... operator yields the number of elements in the pack
 * ([temp.variadic]).  A sizeof... expression is a pack expansion
 * ([temp.variadic])."  An instantiation's pack; a template's own is not
 * analysed.
 */
AnalysisResult SemanticAnalysis::pack_size(SyntaxRef n, ExpressionMeaning &m)
{
    uint32_t name = tokens.identifier(first_element(n.elements(3)).token());
    Optional<sema::Pack> pack = find_pack(name);
    if (!pack) {
        /* a name that is certainly no pack is the error; one that may be a
           pack the analysis does not bind (a function parameter pack of
           reference type, a template's own) is not */
        LookupResult found = lookup_unqualified(name, LookupFilter::Any);
        if (found.entity && !own_pack_parameter(name)) {
            const Entity &x = entity_table[found.entity];
            bool no_pack = x.kind == Entity::Kind::ClassType ||
                           x.kind == Entity::Kind::Enumeration ||
                           x.kind == Entity::Kind::Enumerator ||
                           x.kind == Entity::Kind::Function ||
                           x.kind == Entity::Kind::NamespaceEntity ||
                           (x.kind == Entity::Kind::Variable &&
                            is_namespace(declared_or_none(x.enclosing)));
            if (no_pack)
                return ill_formed(n,
                                  "the identifier in a sizeof... expression "
                                  "shall name a pack",
                                  "expr.sizeof");
        }
        return not_supported_because(
            n, "temp.variadic", "a sizeof... of a pack that has no rules here");
    }
    m.type = QualifiedType::make(
        type_table.fundamental(size_fundamental_type()), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Constant;
    m.value = entity_table[pack].member_count;
    m.node = expression_node(SemanticNode::Kind::Constant, m, n.first_token());
    return AnalysisResult::WellFormed;
}

/*
 * [expr.sizeof]/1: "The sizeof operator shall not be applied to an
 * expression that has function or incomplete type, to the parenthesized
 * name of such types, or to a glvalue that designates a bit-field."
 * [expr.alignof]/1: "The operand shall be a type-id representing a complete
 * object type, or an array thereof, or a reference to one of those types."
 * [expr.sizeof]/2 and [expr.alignof]/3: a reference's operand is the
 * referenced type.  The one place that says whether a type has a size and an
 * alignment: size_of_type and alignment_of_type give 0 for the rest.
 */
AnalysisResult SemanticAnalysis::sized_operand(SyntaxRef n, bool alignment,
                                               QualifiedType operand)
{
    const char *subclause = "expr.sizeof";
    const char *incomplete =
        "the sizeof operator shall not be applied to an expression that has "
        "function or incomplete type, or to the parenthesized name of such "
        "types";
    if (alignment) {
        subclause = "expr.alignof";
        incomplete = "the operand of alignof shall represent a complete "
                     "object type, or an array thereof, or a reference to "
                     "one of those types";
    }
    QualifiedType t = operand;
    /* a reference's operand is the referenced type's */
    while (type_table[t.unqualified()].kind == Type::Kind::LvalueReference ||
           type_table[t.unqualified()].kind == Type::Kind::RvalueReference)
        t = type_table[t.unqualified()].operand;
    /* an array: its element's, an unknown bound only for alignof ("or an
       array thereof") */
    while (type_table[t.unqualified()].kind == Type::Kind::Array) {
        if (!type_table[t.unqualified()].bound_known && !alignment)
            return ill_formed(n, incomplete, subclause);
        t = type_table[t.unqualified()].operand;
    }
    const struct Type record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::Function:
        return ill_formed(n, incomplete, subclause);
    case Type::Kind::Fundamental:
        if (record.fundamental == FundamentalType::Void)
            return ill_formed(n, incomplete, subclause);
        return AnalysisResult::WellFormed;
    case Type::Kind::ClassType: {
        /* [temp.inst]/2: a specialization named only is defined here */
        require_complete(declared_or_none(record.entity));
        const Entity &c = entity_table[record.entity];
        if (c.kind == Entity::Kind::None && c.instantiation && !substituting)
            /* [temp.inst]/2: a specialization whose definition failed (the
               instantiation reported why, a rule broken or one not
               implemented): it has no size */
            return not_supported_because(n, "temp.inst",
                                         "sizeof or alignof of a "
                                         "specialization whose definition "
                                         "failed");
        if (c.kind != Entity::Kind::ClassType)
            /* a class whose definition was not analysed */
            return not_supported_because(n, "class.pre",
                                         "sizeof or alignof of a class type "
                                         "whose entity is not a class");
        /* [class.mem]/6: a class is incomplete until its closing brace
           (the size is 0 until then; an empty class's is 1) */
        if (!entity_table[record.entity].details().size)
            return ill_formed(n, incomplete, subclause);
        return AnalysisResult::WellFormed;
    }
    case Type::Kind::Enumeration:
        /* [dcl.enum]/6: an enumeration is incomplete until its underlying
           type is fixed or its enumerators are defined */
        if (!enumeration_of(t))
            return ill_formed(n, incomplete, subclause);
        return AnalysisResult::WellFormed;
    case Type::Kind::TemplateParameter:
    case Type::Kind::Dependent:
    case Type::Kind::PackExpansion:
    case Type::Kind::Placeholder:
    case Type::Kind::None:
        /* [temp.dep.constexpr]/2: value-dependent (or, a placeholder, not
           yet a type): the operand of a template's own declaration */
        return not_supported_because(
            n, "temp.dep.constexpr",
            "sizeof or alignof of a type not yet known in a template");
    default:
        if (!size_of_type(t) && !no_bytes_type(t))
            return not_supported_because(
                n, "basic.compound",
                "sizeof or alignof of a type with no known size");
        return AnalysisResult::WellFormed;
    }
}

/*
 * [expr.pre.incr]/1: "The operand shall be a modifiable lvalue.  The type
 * of the operand shall be an arithmetic type other than cv bool, or a
 * pointer to a completely-defined object type. ... The result is the
 * updated operand; it is an lvalue".  [expr.post.incr]/1: "The result is
 * a prvalue.  The type of the result is the cv-unqualified version of the
 * type of the operand."  The operand is modified: never a constant
 * expression here ([expr.const]/5.16).
 */
AnalysisResult SemanticAnalysis::increment(SyntaxRef n, SyntaxElement operand,
                                           bool decrement, bool postfix,
                                           ExpressionMeaning &m)
{
    /* [ext:clang_atomic] ++ and -- of an atomic object: one atomic
       read-modify-write (C's code generator) */
    atomic_object_operand = true;
    /* [ext:microsoft_declspec] (a property operand: its get= and put=
       calls, property_use) */
    ScopedValue<PropertyWrite> written(property_write, PropertyWrite());
    property_write = {.expression = n, .operand = operand, .postfix = postfix};
    property_write.op = PreprocessingOpOrPunc::PlusPlus;
    if (decrement)
        property_write.op = PreprocessingOpOrPunc::MinusMinus;
    VTRY(r, expression(operand, m));
    if (!property_write.expression)
        return r;
    property_write = PropertyWrite();
    return increment_of(n, n.first_token(), operand, decrement, postfix, m);
}

/* ... of the operand analysed as m (its syntax operand, none for an
   operand [stmt.ranged]/1 makes) */
AnalysisResult SemanticAnalysis::increment_of(SyntaxRef n, TokenIndex at,
                                              SyntaxElement operand,
                                              bool decrement, bool postfix,
                                              ExpressionMeaning &m)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        /* [over.inc]: an operand of class or enumeration type
           ([over.match.oper]/2) */
        PreprocessingOpOrPunc op = PreprocessingOpOrPunc::PlusPlus;
        if (decrement)
            op = PreprocessingOpOrPunc::MinusMinus;
        bool handled = false;
        r = unary_operator_function(n, at, op, postfix, operand, m, handled);
        if (r != AnalysisResult::WellFormed || handled)
            return r;
    }
    const char *subclause = "expr.pre.incr";
    if (postfix)
        subclause = "expr.post.incr";
    /* [ext:clang_atomic] an atomic object's value type has the rules; the
       prefix forms' result is the atomic object, the postfix forms' a
       value of the value type (clang's) */
    QualifiedType atomic_type;
    if (TypeIndex value = atomic_value_type(m.type)) {
        atomic_type = m.type;
        m.type = QualifiedType::make(value, m.type.cv());
    }
    /* [basic.lval]/10: "An lvalue is modifiable unless its type is
       const-qualified or is a function type." */
    if (m.category != ValueCategory::Lvalue || m.type.cv().has(cv_const))
        return ill_formed(n, "the operand shall be a modifiable lvalue",
                          subclause);
    /* [over.match.oper]/1: "If no operand of an operator in an expression
       has a type that is a class or an enumeration, the operator is assumed
       to be a built-in operator": for one that has, an overloaded operator
       function may be the meaning */
    {
        Type::Kind operand_kind = type_table[m.type.unqualified()].kind;
        Optional<sema::Class> operand_class = {};
        if (operand_kind == Type::Kind::ClassType)
            operand_class = as_class(type_table[m.type.unqualified()].entity);
        /* [impl.clang] a class that lost a member to an error clang
           reported (an operator function it keeps, invalid): the use is a
           follow-on it does not report; in a constexpr function it makes
           the body never constant, which is not judged */
        bool in_constexpr =
            function_state.active && function_state.function &&
            function_state.function.value().constexpr_function();
        if (!substituting && operand_class &&
            entity_table[operand_class.value()].member_ill_formed) {
            if (in_constexpr)
                return not_supported_because(
                    n, "over.match.oper",
                    "an increment or decrement of a class that lost a member, "
                    "in a constexpr function");
            IncrementKind kind = IncrementKind::PreIncrement;
            if (decrement)
                kind = IncrementKind::PreDecrement;
            if (postfix) {
                m.type = QualifiedType::make(m.type.unqualified(), cv_none);
                m.category = ValueCategory::Prvalue;
                kind = IncrementKind::PostIncrement;
                if (decrement)
                    kind = IncrementKind::PostDecrement;
            }
            m.evaluation = Constness::NotConstant;
            m.entity = {};
            m.node = expression_node(SemanticNode::Kind::Increment, m, at,
                                     m.node, 0, static_cast<uint8_t>(kind));
            return AnalysisResult::WellFormed;
        }
        /* (no operator function was found, and no built-in candidate
           takes the operand: [over.built]/3's take an lvalue of an
           arithmetic or pointer type, which neither an enumeration nor a
           class without conversion functions converts to) */
        if (operand_kind == Type::Kind::Enumeration ||
            (operand_class &&
             !has_implicit_conversion_functions(operand_class.value())))
            return ill_formed(n,
                              "the type of the operand shall be an arithmetic "
                              "type other than cv bool, or a pointer to a "
                              "completely-defined object type",
                              subclause);
        if (operand_kind == Type::Kind::ClassType ||
            operand_kind == Type::Kind::Enumeration)
            return not_supported_because(
                n, "over.match.oper",
                "an increment or decrement of a class or enumeration operand");
    }
    FundamentalType t = fundamental_of(m.type);
    /* [diff.cpp14.expr]/1: ++ of a bool operand, deprecated, removed in
       C++17 */
    bool bool_allowed =
        !decrement && tokens.files.behavior.has(LanguageFeature::BoolIncrement);
    /* (clang's _BitInt: an integer type, its increment not analysed) */
    if (type_table[m.type.unqualified()].kind == Type::Kind::BitInt)
        return not_supported_because(n, subclause,
                                     "an increment or decrement of a _BitInt");
    if ((t == FundamentalType::Bool && !bool_allowed) ||
        (!is_arithmetic(m.type) && !is_pointer(m.type)))
        return ill_formed(n,
                          "the type of the operand shall be an arithmetic "
                          "type other than cv bool, or a pointer to a "
                          "completely-defined object type",
                          subclause);
    /* a pointer to a class not defined (yet) or being defined (no size): not a pointer to a
       completely-defined object type, ill-formed (in a requires-expression
       the requirement is unsatisfied: libstdc++'s __cpp17_iterator of
       basic_json*, inside basic_json) */
    if (is_pointer(m.type) && is_object_pointer(m.type)) {
        const struct Type &pointee =
            type_table[type_table[m.type.unqualified()].operand.unqualified()];
        /* ([temp.inst]/1: the class is completed, instantiated if it is a
           specialization, where its completeness matters) */
        if (pointee.kind == Type::Kind::ClassType)
            require_complete(declared_or_none(pointee.entity));
        if (pointee.kind == Type::Kind::ClassType &&
            (!entity_table[pointee.entity].defined ||
             !size_of_type(type_table[m.type.unqualified()].operand)))
            return ill_formed(n,
                              "the type of the operand shall be an "
                              "arithmetic type other than cv bool, or a "
                              "pointer to a completely-defined object type",
                              subclause);
    }
    /* [expr.pre.incr]/1: "a pointer to a completely-defined object type":
       void and function pointers are not (clang: an error, so in a
       requires-expression the requirement is unsatisfied) */
    if (is_pointer(m.type) && !is_object_pointer(m.type))
        return ill_formed(n,
                          "the type of the operand shall be an arithmetic "
                          "type other than cv bool, or a pointer to a "
                          "completely-defined object type",
                          subclause);
    if (is_pointer(m.type) &&
        type_table[type_table[m.type.unqualified()].operand.unqualified()]
                .kind == Type::Kind::Array &&
        !size_of_type(type_table[m.type.unqualified()].operand))
        return ill_formed(n,
                          "the type of the operand shall be an arithmetic "
                          "type other than cv bool, or a pointer to a "
                          "completely-defined object type",
                          subclause);
    if (is_pointer(m.type) &&
        !size_of_type(type_table[m.type.unqualified()].operand))
        return not_supported_because(n, subclause,
                                     "an increment or decrement of a pointer "
                                     "without a sized object type");
    /* [expr.const]/5.16: the modification of a variable whose lifetime
       did not begin within the evaluation (the evaluator's, inside a
       constexpr function's); another glvalue (a call's, *p) may designate
       an object whose lifetime did (a temporary bound to a reference
       parameter that the function returns) */
    if (m.node && semantics[m.node].kind == SemanticNode::Kind::Entity)
        m.evaluation = Constness::NotConstant;
    else if (m.evaluation != Constness::NotConstant)
        m.evaluation = Constness::Unknown;
    m.entity = {};
    IncrementKind kind = IncrementKind::PreIncrement;
    if (decrement)
        kind = IncrementKind::PreDecrement;
    if (postfix) {
        m.category = ValueCategory::Prvalue;
        /* [expr.post.incr]/1: the value is a prvalue, not a bit-field */
        m.bit_field_width = 0;
        m.type = QualifiedType::make(m.type.unqualified(), cv_none);
        kind = IncrementKind::PostIncrement;
        if (decrement)
            kind = IncrementKind::PostDecrement;
    }
    if (atomic_type.unqualified() && !postfix)
        m.type = atomic_type;
    m.node = expression_node(SemanticNode::Kind::Increment, m, at, m.node, 0,
                             static_cast<uint8_t>(kind));
    return AnalysisResult::WellFormed;
}

/*
 * [expr.unary.op]: the unary operators *, &, +, -, ! and ~; [expr.pre.incr]
 * prefix ++ and --; [expr.sizeof] and [expr.alignof].
 */
AnalysisResult SemanticAnalysis::unary(SyntaxRef n, ExpressionMeaning &m)
{
    if (n.size() < 2 || !first_element(n.elements()).is_token())
        return not_supported_because(
            n, "expr.unary",
            "a unary expression without a leading operator or keyword");
    const Token &op = tokens[first_element(n.elements()).token()];
    if (op.kind == TokenKind::Keyword) {
        StandardKeyword kw = syntax_parser.keyword_of(op);
        if (kw == StandardKeyword::Sizeof)
            return size_of(n, false, m);
        if (kw == StandardKeyword::Alignof)
            return size_of(n, true, m);
        if (syntax_parser.extension_keyword_of(op) ==
            ExtensionKeyword::Datasizeof)
            return size_of(n, false, m, true);
        ExtensionKeyword ek = syntax_parser.extension_keyword_of(op);
        if (ek == ExtensionKeyword::Real || ek == ExtensionKeyword::Imag) {
            ExpressionMeaning operand;
            VTRY(r, expression(first_element(n.elements(1)), operand));
            const struct Type ot = type_table[operand.type.unqualified()];
            if (ot.kind != Type::Kind::Complex)
                return not_supported_because(
                    n, "ext.gnu",
                    "__real__ or __imag__ of an operand that is not complex");
            uint8_t part = 0;
            if (ek == ExtensionKeyword::Imag)
                part = 1;
            m = ExpressionMeaning();
            /* [impl.clang] the part of a const complex is not const */
            Qualifiers cv = cv_none;
            if (operand.type.cv().has(cv_volatile))
                cv = cv_volatile;
            m.type = QualifiedType::make(ot.operand.unqualified(), cv);
            m.category = operand.category;
            m.evaluation = operand.evaluation;
            /* (no value is taken here: the evaluator reads the node) */
            if (m.evaluation == Constness::Constant)
                m.evaluation = Constness::Unknown;
            m.beyond_integral_constant = true;
            m.node = expression_node(SemanticNode::Kind::ComplexPart, m,
                                     n.first_token(), operand.node, 0, part);
            return AnalysisResult::WellFormed;
        }
        return not_supported_because(
            n, "expr.unary", "a unary expression with an unhandled keyword");
    }
    if (op.kind != TokenKind::OperatorOrPunctuator || n.size() != 2)
        return not_supported_because(
            n, "expr.unary",
            "a unary expression with an unhandled operator form");
    PreprocessingOpOrPunc o = preprocessing_op_or_punc_primary(op.op_or_punc);
    if (o == PreprocessingOpOrPunc::PlusPlus ||
        o == PreprocessingOpOrPunc::MinusMinus)
        return increment(n, first_element(n.elements(1)),
                         o == PreprocessingOpOrPunc::MinusMinus, false, m);
    /* [expr.unary.op]/4: "A pointer to member is only formed when an
       explicit & is used and its operand is a qualified-id not enclosed in
       parentheses." */
    AnalysisResult r{};
    {
        ScopedValue operand(member_pointer_operand, {});
        if (o == PreprocessingOpOrPunc::Ampersand &&
            first_element(n.elements(1)).is(SyntaxKind::QualifiedId))
            member_pointer_operand = first_element(n.elements(1));
        /* [ext:clang_atomic] &a of an atomic object a: its address */
        atomic_object_operand = o == PreprocessingOpOrPunc::Ampersand;
        r = expression(first_element(n.elements(1)), m);
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    if (m.node && semantics[m.node].kind == SemanticNode::Kind::MemberPointer)
        return AnalysisResult::WellFormed;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    TokenIndex at = first_element(n.elements()).token();
    if (o == PreprocessingOpOrPunc::Star)
        return indirection_of(n, at, first_element(n.elements(1)), m);
    /* [over.unary]: an operand of class or enumeration type
       ([over.match.oper]/2) */
    bool handled = false;
    r = unary_operator_function(n, at, o, false, first_element(n.elements(1)),
                                m, handled);
    if (r != AnalysisResult::WellFormed || handled)
        return r;
    switch (o) {
    case PreprocessingOpOrPunc::Ampersand: {
        /* [expr.unary.op]/3: "The operand shall be an lvalue or a
           qualified-id. ... if the type of the expression is T, the result
           has type "pointer to T" and is a prvalue" */
        if (m.category != ValueCategory::Lvalue &&
            type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
            /* [impl.clang] the address of a class temporary: an error
               clang makes a warning (-Waddress-of-temporary); as a
               warning, the pointer to the temporary is not analysed */
            DiagnosticId id = DiagnosticId::SemaAddressOfTemporary;
            if (diagnostics.severity_now(id) == DiagnosticSeverity::Error)
                return extension_used(id, at, "");
            VTRY(warned, extension_used(id, at, ""));
            m.category = ValueCategory::Lvalue;
        }
        /* (/3.1, a pointer to member, is member_pointer_constant's) */
        if (m.category != ValueCategory::Lvalue)
            return ill_formed(n,
                              "the operand of the unary & operator shall "
                              "be an lvalue",
                              "expr.unary.op");
        if (m.bit_field_width)
            return address_of_bit_field(n.first_token());
        if (vector_element(m))
            /* [ext:gnu_vector_size] clang: "address of vector element
               requested" */
            return ill_formed(n, "the address of a vector element", "ext.gnu");
        VTRY(named, immediate_function_named(n, m.node));
        address_of_glvalue(at, m);
        return AnalysisResult::WellFormed;
    }
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
    case PreprocessingOpOrPunc::Tilde: {
        VTRY_SET(r, operand_value(n, m));
        /* [expr.unary.op]/7, /8, /10: "arithmetic or unscoped
           enumeration type", "integral or unscoped enumeration type" */
        promote_enumeration(m);
        if (is_vector_kind(type_table[m.type.unqualified()].kind)) {
            /* [ext:gnu_vector_size] +, - and ~ lane by lane: ~ of integer
               elements, a vector of the operand's type */
            if (o == PreprocessingOpOrPunc::Tilde &&
                !is_integral(type_table[m.type.unqualified()].operand))
                return ill_formed(n,
                                  "the operand of ~ shall be a vector of "
                                  "integer elements",
                                  "ext.gnu");
            m.type = QualifiedType::make(m.type.unqualified(), cv_none);
            m.evaluation = Constness::Unknown;
            m.beyond_integral_constant = true;
            break;
        }
        if (o == PreprocessingOpOrPunc::Plus && is_pointer(m.type)) {
            /* [expr.unary.op]/7: "or pointer type" */
            break;
        }
        bool allowed = is_arithmetic(m.type);
        if (o == PreprocessingOpOrPunc::Tilde)
            allowed = is_integral(m.type);
        if (!allowed) {
            /* [expr.unary.op]: a scoped enumeration converts to no
               arithmetic type (clang: "invalid argument type") */
            if (scoped_enumeration(m.type) &&
                !depends_on_template_parameter(m.type))
                return ill_formed(n,
                                  "the operand of a built-in unary operator "
                                  "shall have arithmetic type",
                                  "expr.unary.op");
            if (fundamental_of(m.type) == FundamentalType::None &&
                !is_pointer(m.type))
                return not_supported_because(
                    n, "expr.unary.op",
                    "a unary operator on an operand of an unhandled type");
            if (o == PreprocessingOpOrPunc::Plus)
                return ill_formed(n,
                                  "the operand of the unary + operator shall "
                                  "have arithmetic, unscoped enumeration, or "
                                  "pointer type",
                                  "expr.unary.op");
            if (o == PreprocessingOpOrPunc::Minus)
                return ill_formed(n,
                                  "the operand of the unary - operator shall "
                                  "have arithmetic or unscoped enumeration "
                                  "type",
                                  "expr.unary.op");
            return ill_formed(n,
                              "the operand of ~ shall have integral or "
                              "unscoped enumeration type",
                              "expr.unary.op");
        }
        /* "Integral promotion is performed on integral or enumeration
           operands." */
        promote(m);
        /* the result is a prvalue of its own, no bit-field: the values a
           width could hold are no longer its range ([dcl.init.list]/7.4) */
        m.bit_field_width = 0;
        FundamentalType t = fundamental_of(m.type);
        if (m.evaluation != Constness::Constant ||
            o == PreprocessingOpOrPunc::Plus)
            break;
        m.evaluation = fold_unary(b, o, t, m.value, m.value);
        break;
    }
    case PreprocessingOpOrPunc::Exclamation: {
        /* [expr.unary.op]/9: "The operand of the logical negation operator
           ! is contextually converted to bool; its value is true if the
           converted operand is false and false otherwise.  The type of the
           result is bool." */
        if (is_vector_kind(type_table[m.type.unqualified()].kind))
            return vector_logical_not(n, at, m);
        VTRY_SET(r, contextual_bool(n, m));
        m.value = !m.value;
        break;
    }
    default:
        return not_supported_because(
            n, "expr.unary", "a unary expression with an unhandled operator");
    }
    m.node = expression_node(SemanticNode::Kind::Unary, m, at, m.node, 0,
                             static_cast<uint8_t>(o));
    return AnalysisResult::WellFormed;
}

/* [expr.unary.op]/1: *m of the operand analysed as m (its syntax operand,
   none for an operand [stmt.ranged]/1 makes) */
AnalysisResult SemanticAnalysis::indirection_of(SyntaxRef n, TokenIndex at,
                                                SyntaxElement operand,
                                                ExpressionMeaning &m)
{
    {
        /* [over.unary]: an operand of class or enumeration type
           ([over.match.oper]/2) */
        bool handled = false;
        AnalysisResult r = unary_operator_function(
            n, at, PreprocessingOpOrPunc::Star, false, operand, m, handled);
        if (r != AnalysisResult::WellFormed || handled)
            return r;
    }
    /* [expr.unary.op]/1: "the expression to which it is applied shall
       be a pointer to an object type, or a pointer to a function type
       and the result is an lvalue referring to the object or function
       to which the expression points.  If the type of the expression
       is "pointer to T", the type of the result is "T"." */
    VTRY(r, operand_value(n, m));
    if (!is_pointer(m.type)) {
        const struct Type &object = type_table[m.type.unqualified()];
        /* (a class: no built-in candidate, [over.built]/6, was viable) */
        if (fundamental_of(m.type) == FundamentalType::None &&
            object.kind != Type::Kind::Enumeration &&
            object.kind != Type::Kind::ClassType)
            return not_supported_because(
                n, "expr.unary.op",
                "indirection through an operand of an unhandled type");
        return ill_formed(n,
                          "the operand of unary * shall be a pointer to an "
                          "object type, or a pointer to a function type",
                          "expr.unary.op");
    }
    QualifiedType pointee = type_table[m.type.unqualified()].operand;
    if (fundamental_of(pointee) == FundamentalType::Void)
        /* clang's extension, a warning */
        return not_supported_because(n, "expr.unary.op",
                                     "indirection through a pointer to void");
    m.type = pointee;
    m.category = ValueCategory::Lvalue;
    if (m.evaluation != Constness::NotConstant)
        m.evaluation = Constness::Unknown;
    m.node = expression_node(SemanticNode::Kind::Indirection, m, at, m.node);
    return AnalysisResult::WellFormed;
}

/* [expr.unary.op]/3.2: "if the operand is an lvalue of type T, the
   resulting expression is a prvalue of type "pointer to T" whose result is
   a pointer to the designated object": m becomes it */
void SemanticAnalysis::address_of_glvalue(TokenIndex at, ExpressionMeaning &m)
{
    m.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
    m.category = ValueCategory::Prvalue;
    if (m.evaluation == Constness::Constant)
        m.evaluation = Constness::Unknown;
    m.entity = {};
    m.string_literal = 0;
    m.node = expression_node(SemanticNode::Kind::Address, m, at, m.node);
}

/* [class.bit]/3: "The address-of operator & shall not be applied to a
   bit-field, so there are no pointers to bit-fields." */
AnalysisResult SemanticAnalysis::address_of_bit_field(TokenIndex t)
{
    return ill_formed_at_token(t,
                               "the address-of operator & shall not be "
                               "applied to a bit-field",
                               "class.bit");
}

/*
 * [abi:data-member-pointers]: a data member pointer's value, "the data
 * member's offset in bytes from the address point of an object of the
 * base type": a variant member of an anonymous union or struct is at its
 * unnamed objects' offsets plus its own ([class.union.anon]/1).
 */
uint64_t SemanticAnalysis::member_pointer_offset(sema::Field member) const
{
    uint64_t offset = entity_table[member].details().offset;
    for (sema::Scope c = scope_at(entity_table[member].enclosing);
         !c.is_global() && entity_table[c].kind == Entity::Kind::ClassType &&
         entity_table[c].details().anonymous_object &&
         entity_table[entity_table[c].details().anonymous_object]
             .nonstatic_member;) {
        const sema::Declared object =
            declared_of(entity_table[c].details().anonymous_object);
        offset += entity_table[object].details().offset;
        c = entity_table[object].enclosing;
    }
    return offset;
}

/*
 * [expr.unary.op]/3.1: "If the operand is a qualified-id naming a
 * non-static or variant member m of some class C with type T, the result
 * has type "pointer to member of class C of type T" and is a prvalue
 * designating C::m."  C is the class m is declared in, whatever class the
 * nested-name-specifier names.
 */
AnalysisResult
SemanticAnalysis::member_pointer_constant(TokenIndex t, sema::FieldOrFunction e,
                                          ExpressionMeaning &m,
                                          sema::Class naming)
{
    const Entity &x = entity_table[e];
    sema::Scope c = scope_at(x.enclosing);
    /* [expr.unary.op]/3.1 with [class.union.anon]/1: a variant member of
       an anonymous union is a member of the class whose member the
       union's unnamed object is (cwg1800: &A::n has type int A::*); its
       offset is the objects' plus its own (member_pointer_offset) */
    while (!c.is_global() && x.kind == Entity::Kind::Variable &&
           entity_table[c].kind == Entity::Kind::ClassType &&
           entity_table[c].details().anonymous_object &&
           entity_table[entity_table[c].details().anonymous_object]
               .nonstatic_member)
        c = entity_table[entity_table[c].details().anonymous_object].enclosing;
    if (x.kind != Entity::Kind::Variable && x.kind != Entity::Kind::Function)
        return not_supported_because(
            current_declaration, "expr.unary.op",
            "a pointer to a member that is neither a variable nor a function");
    if (c.is_global() || entity_table[c].kind != Entity::Kind::ClassType ||
        (!entity_table[c].name && !entity_table[c].details().lambda &&
         /* ([dcl.typedef]/9's typedef name for linkage names it) */
         !entity_table[c].details().linkage_name))
        /* a variant member of an anonymous union: its offset is the
           union's plus its own */
        return not_supported_because(
            current_declaration, "expr.unary.op",
            "a pointer to a member of an unnamed or unsuitable class");
    /* [class.protected]/1: "When forming a pointer to member, the
       nested-name-specifier shall denote C or a class derived from C": the
       class the nested-name-specifier names stands for the object's */
    VTRY(allowed, member_access_allowed(t, declared_of(e), naming));
    if (x.bit_field)
        return address_of_bit_field(t);
    const struct Type &member = type_table[x.type.unqualified()];
    if (member.kind == Type::Kind::LvalueReference ||
        member.kind == Type::Kind::RvalueReference)
        /* [dcl.mptr]/3: "A pointer to member shall not point to ... a
           member with reference type" */
        return ill_formed_at_token(t,
                                   "a pointer to member shall not point to a "
                                   "member with reference type",
                                   "dcl.mptr");
    /* [dcl.fct]/1: the function type of a member function with a
       cv-qualifier-seq or ref-qualifier has them (the entity keeps them
       as member_cv and member_ref), [ext:gnu_restrict]'s __restrict too */
    QualifiedType pointee = x.type;
    if (x.kind == Entity::Kind::Function &&
        (x.member_cv || x.member_ref != RefQualifier::None)) {
        pointee = QualifiedType::make(
            type_table.function_qualified(x.type.unqualified(), x.member_cv,
                                          x.member_ref),
            cv_none);
    }
    m = ExpressionMeaning();
    m.type =
        QualifiedType::make(type_table.pointer_to_member(c, pointee), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Unknown;
    m.node =
        expression_node(SemanticNode::Kind::MemberPointer, m, t, e.index());
    return AnalysisResult::WellFormed;
}

/*
 * [expr.unary.noexcept]/2: "The result of the noexcept operator is a
 * prvalue of type bool.  The result is false if the full-expression of
 * the operand is potentially-throwing ([except.spec]), and true
 * otherwise."  [except.spec]/6: "An expression E is potentially-throwing
 * if (6.1) E is a function call whose postfix-expression has a function
 * type, or a pointer-to-function type, with a potentially-throwing
 * exception specification, or (6.2) E implicitly invokes a function (such
 * as an overloaded operator, an allocation function in a new-expression,
 * a constructor for a function argument, or a destructor if E is a
 * full-expression) that has a potentially-throwing exception
 * specification, or (6.3) E is a throw-expression, ... or (6.6) any of
 * the immediate subexpressions of E is potentially-throwing."  The
 * operand's semantic tree is walked; a node analysis has no rule for here
 * refuses.
 */
AnalysisResult SemanticAnalysis::noexcept_operator(SyntaxRef n,
                                                   ExpressionMeaning &m)
{
    /* before C++17 a function's exception specification is not part of
       its type, and not kept (parameter-declaration-clause.cpp) */
    if (n.size() != 4)
        return not_supported_because(n, "expr.unary.noexcept",
                                     "a noexcept operator of an unhandled "
                                     "form");
    ExpressionMeaning e;
    unevaluated++;
    AnalysisResult r = expression(first_element(n.elements(2)), e);
    unevaluated--;
    if (r != AnalysisResult::WellFormed)
        return r;
    bool throwing = false;
    VTRY_SET(r, potentially_throwing(n, e.node, throwing, true));
    m = integer_constant(FundamentalType::Bool, !throwing, n.first_token());
    return AnalysisResult::WellFormed;
}

/* [class.temporary]/4, [except.spec]/6.2: whether the node x is a prvalue
   of a class (or an array of one) whose temporary's destruction, at the end
   of the full-expression, can throw */
bool SemanticAnalysis::temporary_destructor_throws(SemanticIndex x)
{
    const SemanticNode &s = semantics[x];
    if (s.category != ValueCategory::Prvalue)
        return false;
    QualifiedType object;
    if (!element_destructor(s.type, object))
        return false;
    bool throws = false;
    class_destructible(class_of(object), throws);
    return throws;
}

/* [except.spec]/6.2 with [dcl.init]/8: whether a special member of class
   type t or of one of its subobjects' classes was defaulted with a
   specification that allows exceptions written (CWG1778), which the member
   declared as the implicit one does not keep: a trivial one that
   value-initialization, a copy or an assignment still invokes */
bool SemanticAnalysis::defaulted_member_throws(QualifiedType t)
{
    const struct Type &k = type_table[t.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return false;
    /* each class once: a hierarchy repeats them exponentially often */
    OwnedArray<sema::Class> classes;
    classes.append(class_of(k.entity));
    for (size_t i = 0; i < classes.size(); i++) {
        const Entity &x = entity_table[classes[i]];
        if (x.kind != Entity::Kind::ClassType)
            continue;
        if (x.defaulted_member_throws)
            return true;
        OwnedArray<sema::Class> subobjects;
        subobject_classes(classes[i], subobjects);
        for (sema::Class c : subobjects)
            if (std::find(classes.begin(), classes.end(), c) == classes.end())
                classes.append(c);
    }
    return false;
}

/* [except.spec]/6 of the semantic node x (0: none) */
AnalysisResult SemanticAnalysis::potentially_throwing(SyntaxRef n,
                                                      SemanticIndex x,
                                                      bool &throwing,
                                                      bool full_expression)
{
    /* a new-expression's initialization is of no temporary */
    SemanticIndex allocated_object = {};
    OwnedArray<SemanticIndex> work;
    if (x)
        work.append(x);
    while (!work.empty() && !throwing) {
        SemanticIndex k = work.back();
        work.resize(work.size() - 1);
        /* an operand with no node of its own (a declval<T>() of the
           traits) cannot throw */
        if (!k)
            continue;
        const SemanticNode s = semantics[k];
        if (full_expression && k != allocated_object &&
            temporary_destructor_throws(k)) {
            throwing = true;
            break;
        }
        /* [impl.clang] a cast to a variably modified type may throw: its
           bound's evaluation is not looked into (a name or address of a
           variable length array is not such a cast) */
        if (s.kind == SemanticNode::Kind::Conversion &&
            has_variable_bound(s.type)) {
            throwing = true;
            break;
        }
        /* a value of a class whose special member was defaulted with a
           throwing specification written: made, copied or assigned by a
           member that does not keep it */
        if (s.kind != SemanticNode::Kind::Entity &&
            defaulted_member_throws(s.type))
            return not_supported_because(
                n, "expr.unary.noexcept",
                "noexcept of a class object whose special member is "
                "defaulted with its specification written");
        switch (s.kind) {
        case SemanticNode::Kind::Constant:
        case SemanticNode::Kind::StringLiteral:
        case SemanticNode::Kind::Entity:
        case SemanticNode::Kind::Zero:
        case SemanticNode::Kind::Allocated:
            break;
        case SemanticNode::Kind::ThrowException:
            /* /6.3 */
            throwing = true;
            break;
        case SemanticNode::Kind::NewObject: {
            /* /6.2: the allocation function (a, a call) and the object's
               initialization (b), an immediate subexpression.  An array of
               a class (d) constructs each element: not here */
            auto made = s.as<SemanticNode::Kind::NewObject>();
            if (made.element_count())
                return not_supported_because(
                    n, "expr.unary.noexcept",
                    "noexcept of a new-expression of an array of a class");
            work.append(made.allocation());
            if (made.initialization())
                work.append(made.initialization());
            allocated_object = made.initialization();
            break;
        }
        case SemanticNode::Kind::Conversion: {
            /* /6: std::bad_cast from a dynamic_cast to a reference
               ([expr.dynamic.cast]/9) */
            if (s.conversion() == ConversionKind::DynamicCastReference)
                throwing = true;
            /* [expr.typeid]/3: std::bad_typeid from the indirection of a
               null pointer */
            SemanticIndex converted =
                s.as<SemanticNode::Kind::Conversion>().operand();
            if (s.conversion() == ConversionKind::TypeIdentification) {
                SemanticIndex operand = converted;
                while (semantics[operand].kind == SemanticNode::Kind::Comma)
                    operand = semantics[operand]
                                  .as<SemanticNode::Kind::Comma>()
                                  .right();
                if (semantics[operand].kind ==
                        SemanticNode::Kind::Indirection ||
                    semantics[operand].kind == SemanticNode::Kind::Subscript)
                    throwing = true;
            }
            if (converted)
                work.append(converted);
            break;
        }
        case SemanticNode::Kind::Unary:
        case SemanticNode::Kind::Address:
        case SemanticNode::Kind::Indirection:
        case SemanticNode::Kind::Increment:
        case SemanticNode::Kind::BindReference:
        case SemanticNode::Kind::Member:
        case SemanticNode::Kind::BoundMemberFunction:
            if (s.children()[0])
                work.append(s.children()[0]);
            break;
        case SemanticNode::Kind::Binary:
        case SemanticNode::Kind::LogicalAnd:
        case SemanticNode::Kind::LogicalOr:
        case SemanticNode::Kind::Assignment:
        case SemanticNode::Kind::Comma:
        case SemanticNode::Kind::Subscript:
            work.append(s.children()[0]);
            work.append(s.children()[1]);
            break;
        case SemanticNode::Kind::Conditional: {
            auto chosen = s.as<SemanticNode::Kind::Conditional>();
            work.append(chosen.condition());
            work.append(chosen.when_true());
            work.append(chosen.when_false());
            break;
        }
        case SemanticNode::Kind::InitializerList: {
            auto list = s.as<SemanticNode::Kind::InitializerList>();
            for (uint32_t i = 0; i < list.elements_count(); i++)
                work.append(semantics.nodes(list.elements_first())[i]);
            break;
        }
        case SemanticNode::Kind::Call: {
            /* /6.1: the callee's function type */
            auto invocation = s.as<SemanticNode::Kind::Call>();
            SemanticIndex callee_node = invocation.callee();
            QualifiedType t = semantics[callee_node].type;
            if (type_table[t.unqualified()].kind == Type::Kind::Pointer)
                t = type_table[t.unqualified()].operand;
            const Optional<sema::FunctionType> f = as_function_type(t);
            if (!f)
                return not_supported_because(
                    n, "expr.unary.noexcept",
                    "noexcept of a call whose callee has no function type");
            /* clang: a function with the nothrow attribute has a
               non-throwing type */
            const SemanticNode &callee = semantics[callee_node];
            bool nothrow =
                callee.kind == SemanticNode::Kind::Entity &&
                callee.as<SemanticNode::Kind::Entity>().entity() &&
                callee.declared_a().entity().gnu_flags.has(GnuFlag::Nothrow);
            /* [impl.clang] the attribute is ignored with a
               noexcept(false): whether there is one is not kept */
            bool quiet = f->non_throwing();
            /* [temp.inst]/15: a specialization's specification not
               instantiated yet (deferred, or one that needs itself): its
               type does not say it */
            if (callee.kind == SemanticNode::Kind::Entity &&
                callee.as<SemanticNode::Kind::Entity>().entity() &&
                callee.declared_a().entity().exceptions.allows ==
                    ExceptionSpecification::Allowance::Unknown)
                return not_supported_because(
                    n, "expr.unary.noexcept",
                    "noexcept of a call whose specification is not known");
            if (!tokens.files.behavior.has(
                    LanguageFeature::ExceptionSpecificationInType)) {
                /* before C++17 the specification is the function's, and
                   one called through a pointer is not followed */
                if (callee.kind != SemanticNode::Kind::Entity ||
                    !callee.as<SemanticNode::Kind::Entity>().entity())
                    return not_supported_because(
                        n, "expr.unary.noexcept",
                        "noexcept of an indirect call before C++N");
                ExceptionSpecification::Allowance allows =
                    callee.declared_a().entity().exceptions.allows;
                if (allows == ExceptionSpecification::Allowance::Unknown)
                    return not_supported_because(
                        n, "expr.unary.noexcept",
                        "noexcept of a call whose specification is not known");
                /* a constructor or assignment operator with none written
                   may be defaulted, its specification its subobjects' */
                const sema::Declared called_handle = callee.declared_a();
                const Entity &called = called_handle.entity();
                /* (an implicitly declared assignment operator's type says
                   whether it is non-throwing: implicit_assignments) */
                const bool implicit_assignment =
                    called.implicit && called.operator_function &&
                    !called.exceptions.written &&
                    called.details().implemented ==
                        PreprocessingOpOrPunc::Equal;
                /* (a defaulted comparison's is its body's, made at its
                   first use: not known before it) */
                const bool comparison = called.operator_function &&
                                        comparison_operator_name(called.name);
                if (allows == ExceptionSpecification::Allowance::Implicit &&
                    !implicit_assignment &&
                    (called.implicit || called.nonstatic_member ||
                     comparison) &&
                    !called.exceptions.written)
                    return not_supported_because(
                        n, "expr.unary.noexcept",
                        "noexcept of a member call with no specification "
                        "written, before C++N");
                if (!implicit_assignment)
                    quiet = allows == ExceptionSpecification::Allowance::None;
            }
            if (nothrow && !quiet)
                return not_supported_because(
                    n, "expr.unary.noexcept",
                    "noexcept of a call to a nothrow function declared without "
                    "noexcept");
            bool scalar_comparison =
                callee.kind == SemanticNode::Kind::Entity &&
                callee.as<SemanticNode::Kind::Entity>().entity() &&
                callee.declared_a().entity().compares_scalars;
            if (!quiet && !scalar_comparison) {
                throwing = true;
                break;
            }
            work.append(invocation.callee());
            if (invocation.object())
                work.append(invocation.object());
            for (uint32_t i = 0; i < invocation.arguments_count(); i++)
                work.append(semantics.nodes(invocation.arguments_first())[i]);
            break;
        }
        case SemanticNode::Kind::Construct: {
            /* /6.2: the constructor; an implicit one's exception
               specification is its subobjects' ([except.spec]/8-9) */
            auto built = s.as<SemanticNode::Kind::Construct>();
            if (built.constructor()) {
                const Entity &c = entity_table[built.constructor()];
                /* the default member initializers are the default
                   constructor's alone: a copy or move has none */
                if (c.implicit && !built.arguments_count() &&
                    default_initializer_pending(c.enclosing.to_class()))
                    return not_supported_because(
                        n, "except.spec",
                        "noexcept of a constructor whose default member "
                        "initializers are not complete");
                if (c.implicit) {
                    bool known = true;
                    if (implicit_constructor_throws(
                            function_of(built.constructor()), known)) {
                        throwing = true;
                        break;
                    }
                    if (!known)
                        return not_supported_because(
                            n, "except.spec",
                            "noexcept of an implicit constructor with unknown "
                            "exception specification");
                } else if (!tokens.files.behavior.has(
                               LanguageFeature::ExceptionSpecificationInType) &&
                           c.exceptions.allows ==
                               ExceptionSpecification::Allowance::Implicit &&
                           !c.exceptions.written) {
                    /* before C++17 a constructor defaulted on its first
                       declaration keeps no specification: its subobjects'
                       ([except.spec]/8) are not judged here */
                    return not_supported_because(
                        n, "expr.unary.noexcept",
                        "noexcept of a constructor with no specification "
                        "written, before C++N");
                } else if (!function_of(built.constructor())
                                .non_throwing_as_declared()) {
                    throwing = true;
                    break;
                }
            }
            if (built.object())
                work.append(built.object());
            for (uint32_t i = 0; i < built.arguments_count(); i++)
                work.append(semantics.nodes(built.arguments_first())[i]);
            break;
        }
        case SemanticNode::Kind::Destroy: {
            /* [except.spec]/8: an explicit destructor call throws as the
               destructor's specification says (an implicit one's: its
               subobjects') */
            auto destroyed = s.as<SemanticNode::Kind::Destroy>();
            if (destroyed.destructor()) {
                bool throws = false;
                class_destructible(
                    entity_table[destroyed.destructor()].enclosing.to_class(),
                    throws);
                if (throws) {
                    throwing = true;
                    break;
                }
            }
            work.append(destroyed.object());
            break;
        }
        case SemanticNode::Kind::MemberPointer:
            break;
        /* [impl.clang] sizeof of a variable length array cannot throw */
        case SemanticNode::Kind::VariableSize:
            break;
        case SemanticNode::Kind::MemberPointerAccess:
            work.append(s.children()[0]);
            work.append(s.children()[1]);
            break;
        default:
            /* a temporary's destruction, a delete-expression: no rule here */
            return not_supported_because(
                n, "expr.unary.noexcept",
                "noexcept of an operand with a construct that has no rules");
        }
    }
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
