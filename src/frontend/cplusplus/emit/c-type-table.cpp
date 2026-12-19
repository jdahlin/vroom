/* c-type-table.cpp: the C type table the back end reads: C types of C++ types, a class as a C struct,
   parameters, -g's names and enumerations (c-type-table.h; doc/PLAN-cxx-emit.md D4) */
#include <algorithm>
#include <array>

#include "frontend/cplusplus/c-type-table.h"
#include "frontend/cplusplus/call-rules.h"
#include "frontend/cplusplus/print.h"
#include "frontend/cplusplus/symbol-linkage.h"

namespace cplusplus
{

/* ---- types ---------------------------------------------------------- */

/* the C type kinds of the basic types, in BasicType's order */
static constexpr std::array<uint8_t, 21> c_basic_kinds = {{
    cc::AstTypeVoid,
    cc::AstTypeBool,
    cc::AstTypeChar,
    cc::AstTypeSignedChar,
    cc::AstTypeUnsignedChar,
    cc::AstTypeShort,
    cc::AstTypeUnsignedShort,
    cc::AstTypeInt,
    cc::AstTypeUnsignedInt,
    cc::AstTypeLong,
    cc::AstTypeUnsignedLong,
    cc::AstTypeLongLong,
    cc::AstTypeUnsignedLongLong,
    cc::AstTypeInt128,
    cc::AstTypeUint128,
    cc::AstTypeBfloat16,
    cc::AstTypeFloat16,
    cc::AstTypeFloat,
    cc::AstTypeDouble,
    cc::AstTypeLongDouble,
    cc::AstTypeFloat128,
}};

cc::AstQualifiedType CTypeTable::basic(BasicType b, TokenIndex at,
                                       const char *refusal)
{
    switch (b) {
    case BasicType::Void:
        return void_type;
    case BasicType::NullPointer:
        return pointer_to(void_type);
    case BasicType::VaList:
        return cc::ast_builder_type_va_list(c);
    case BasicType::VaListTag:
        return cc::ast_builder_type_va_list_tag(c);
    case BasicType::None:
        fail(refusal, at);
        return cc::ast_builder_type_basic(cc::AstTypeInt);
    default:
        return cc::ast_builder_type_basic(
            c_basic_kinds[static_cast<size_t>(b)]);
    }
}

cc::AstQualifiedType CTypeTable::fundamental(FundamentalType f, TokenIndex at)
{
    BasicTypeTarget target = {
        .microsoft_abi = tokens.files.behavior.microsoft_abi,
        .linux_arm64 = target_id == pp::PpLinuxAarch64,
        .linux_x86_64 = target_id == pp::PpLinuxX8664,
    };
    return basic(basic_type_of(f, target), at, "a bit-precise integer type");
}

int CTypeTable::reference_debug_kind(QualifiedType t) const
{
    if (record(t).kind == Type::Kind::RvalueReference)
        return cc::AstDebugRvalueReference;
    return cc::AstDebugReference;
}

bool CTypeTable::is_reference(QualifiedType t) const
{
    Type::Kind k = record(t).kind;
    return k == Type::Kind::LvalueReference || k == Type::Kind::RvalueReference;
}

/* the C type of a C++ type; a reference is a pointer to what it refers to */
cc::AstQualifiedType CTypeTable::type(QualifiedType t, TokenIndex at)
{
    cover_tables();
    const struct Type &r = record(t);
    cc::AstQualifiedType made = 0;
    switch (r.kind) {
    case Type::Kind::Fundamental:
        made = fundamental(r.fundamental, at);
        break;
    case Type::Kind::BitInt:
        made =
            basic(bit_int_basic_type(r.bound, r.fundamental ==
                                                  FundamentalType::UnsignedInt),
                  at, "a _BitInt wider than 64 bits");
        break;
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::BlockPointer: /* the block's address, as C's ^ */
        made = pointer_to(pointee_type(r.operand, at));
        break;
    case Type::Kind::Array:
        if (r.variable_bound) {
            /* [ext:clang_vla] the bound is evaluated where the array is
               declared: its first mention */
            TypeIndex index = t.unqualified();
            if (!variable_arrays[index]) {
                uint32_t size = variable_bound(r.variable_bound);
                if (!size)
                    return cc::ast_builder_type_basic(cc::AstTypeInt);
                variable_arrays[index] =
                    cc::ast_builder_type_vla(c, type(r.operand, at), size);
            }
            made = variable_arrays[index];
            break;
        }
        made = cc::ast_builder_type_array(c, type(r.operand, at), r.bound,
                                          r.bound_known);
        break;
    case Type::Kind::Atomic:
        made = cc::ast_builder_type_atomic(c, type(r.operand, at));
        break;
    case Type::Kind::Matrix:
        fail("a matrix type", at);
        return cc::ast_builder_type_basic(cc::AstTypeInt);
    case Type::Kind::Complex:
        made = cc::ast_builder_type_complex(c, type(r.operand, at));
        break;
    case Type::Kind::Vector:
        made = cc::ast_builder_type_vector(c, type(r.operand, at), r.bound);
        break;
    case Type::Kind::ExtVector:
        made = cc::ast_builder_type_ext_vector(c, type(r.operand, at), r.bound);
        break;
    case Type::Kind::Function: {
        OwnedArray<cc::AstQualifiedType> parameters;
        CheckedSpan<const QualifiedType> p =
            analysis.type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++) {
            /* (a parameter of an earlier one's type: its C type, made once) */
            uint32_t same = 0;
            while (same < i && !(p[same] == p[i]))
                same++;
            if (same < i) {
                cc::AstQualifiedType made_before = parameters[same];
                parameters.append(made_before);
            } else
                parameters.append(parameter_type(p[i], at));
        }
        refuse_dropped_trivial_abi(r.operand, at);
        made = cc::ast_builder_type_function(c, type(r.operand, at),
                                             parameters.data(),
                                             r.parameter_count, r.variadic);
        break;
    }
    case Type::Kind::ClassType:
        made = class_type(r.entity, at);
        break;
    case Type::Kind::Enumeration: {
        /* [dcl.enum]/8: an enumeration is its underlying type's values,
           and has its representation ([basic.fundamental]/10) */
        FundamentalType u = analysis.as_enumeration(t)->underlying();
        if (u == FundamentalType::None) {
            fail("an incomplete enumeration type", at);
            return cc::ast_builder_type_basic(cc::AstTypeInt);
        }
        made = fundamental(u, at);
        break;
    }
    case Type::Kind::PointerToMember:
        /* [abi:data-member-pointers]: "The basic ABI properties of data
           member pointer types are those of ptrdiff_t." */
        if (record(r.operand).kind == Type::Kind::Function)
            made = member_function_pointer_type();
        else if (tokens.files.behavior.microsoft_abi)
            /* [msvc.layout.memptr]: a 4-byte offset, as the layout says */
            made = cc::ast_builder_type_basic(cc::AstTypeInt);
        else
            made = cc::ast_builder_type_ptrdiff(c);
        break;
    case Type::Kind::Placeholder:
        /* [dcl.spec.auto]/11: a name of an entity whose type has an
           undeduced placeholder is in no expression, so the analysis
           leaves none for code */
        fail("a type with an undeduced placeholder", at);
        return cc::ast_builder_type_basic(cc::AstTypeInt);
    default:
        fail("a pointer to member type", at);
        return cc::ast_builder_type_basic(cc::AstTypeInt);
    }
    /* the qualifiers are C's bits: const 1, volatile 2 */
    if (t.cv())
        made = cc::ast_builder_type_qualified(c, made, c_qualifiers(t.cv()));
    return made;
}

/* the C struct of a class, without fields yet (made once) */
cc::AstQualifiedType CTypeTable::class_tag(EntityIndex e)
{
    if (records[e])
        return records[e];
    const Entity &x = analysis.entity_table[e];
    OwnedBuffer name;
    spelling(e, name);
    if (!x.name && x.details().linkage_name) {
        size_t length = 0;
        const char *s = tokens.files.identifiers.spelling(
            x.details().linkage_name - 1, &length);
        common::buffer_append(name.get(), s, length);
    }
    records[e] =
        cc::ast_builder_type_record(c, name.data(), name.size(), x.union_);
    cc::AstQualifiedType made = records[e];
    OwnedBuffer described, scope;
    debug_class_name(e, described.get());
    debug_scope(e, scope.get());
    cc::ast_builder_type_record_debug_name(c, made, described.data(),
                                           described.size(), scope.data(),
                                           scope.size());
    return records[e];
}

/*
 * A class as a C struct of its non-static data members (and base class
 * subobjects that are not empty), in order, at the offsets of the Itanium
 * layout ([abi:class-types]), which are C's for a POD ([abi:layout]).
 * Where they are not, the struct says them anyway:
 *   - a member the ABI places after where C would (an empty subobject
 *     moved by a conflict, II) has a char array of padding before it;
 *   - a base whose tail padding the class reuses (a member placed before
 *     the base's sizeof ends: [abi:pod]) is the base's struct without its
 *     tail padding (data_type), which a member access reads as the base's
 *     type;
 *   - the struct ends with padding to the class's size.
 * The offsets C gives are checked against the analysis's.
 */
cc::AstQualifiedType CTypeTable::data_type(EntityIndex e, TokenIndex at)
{
    if (!data_records[e])
        data_records[e] = class_type(e, at, true);
    return data_records[e];
}

cc::AstQualifiedType CTypeTable::class_type(EntityIndex e, TokenIndex at,
                                            bool data_only)
{
    if (!data_only && records[e] && !deferred_class[e])
        return records[e];
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::ClassType) {
        fail("a class whose definition was not analysed", at);
        return cc::ast_builder_type_basic(cc::AstTypeInt);
    }
    cc::AstQualifiedType made = 0;
    if (data_only) {
        made = cc::ast_builder_type_record(c, "", 0, false);
    } else {
        made = class_tag(e);
        deferred_class[e] = 0;
    }
    if (!x.details().size)
        /* incomplete: a pointer to it is all a program can have */
        return made;
    classes_in_progress++;
    ClassStructPlan plan = class_struct_plan(analysis, e, data_only);
    uint64_t whole = plan.whole;
    OwnedArray<cc::AstQualifiedType> fields;
    OwnedArray<const char *> names;
    OwnedArray<size_t> lengths;
    OwnedArray<uint32_t> aligned;
    OwnedArray<uint8_t> packed;
    OwnedArray<int32_t> widths;
    /* the generated names (__base, __pad), NUL-separated, for the fields
       generated_fields lists, in its order */
    OwnedBuffer generated;
    OwnedArray<size_t> generated_fields;
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    auto add = [&](cc::AstQualifiedType t, const char *n, size_t length,
                   uint32_t align, bool pack, int32_t width) {
        fields.append(t);
        names.append(n);
        lengths.append(length);
        aligned.append(align);
        packed.append(pack);
        widths.append(width);
    };
    auto add_generated = [&](cc::AstQualifiedType t, uint32_t align, bool pack,
                             int32_t width) {
        generated_fields.append(fields.size());
        add(t, "", 0, align, pack, width);
    };
    const OwnedArray<EntityIndex> &member_order = plan.member_order;
    for (const ClassStructSlot &slot : plan.slots) {
        switch (slot.kind) {
        case ClassStructSlot::Kind::VirtualTablePointer:
            add(pointer_to(cc::ast_builder_type_pointer(c, void_type)),
                "__vptr", 6, 0, false, -1);
            break;
        case ClassStructSlot::Kind::Padding:
            print(generated.get(), "__pad", fields.size());
            common::buffer_append(generated.get(), "", 1);
            add_generated(cc::ast_builder_type_array(c, byte, slot.size, true),
                          0, false, -1);
            break;
        case ClassStructSlot::Kind::Member: {
            EntityIndex member = slot.member;
            const Entity &m = analysis.entity_table[member];
            cc::AstQualifiedType t = type(m.type, at);
            if (slot.tail == TailUse::NonVirtualPart) {
                const Entity &of = analysis.entity_table[record(m.type).entity];
                t = cc::ast_builder_type_array(c, byte, of.details().nv_size,
                                               true);
                tail_reused[member] = 1;
            } else if (slot.tail == TailUse::DataOnly) {
                t = data_type(record(m.type).entity, at);
                tail_reused[member] = 1;
            }
            c_fields[member] = fields.size();
            if (m.base_subobject || (!m.name && !m.bit_field)) {
                /* a base class subobject or an anonymous union's object: a
                   field no C name can refer to */
                print(generated.get(), "__base", slot.ordinal);
                common::buffer_append(generated.get(), "", 1);
                add_generated(t, slot.alignment, slot.packed, slot.width);
            } else if (!m.name) {
                /* an unnamed bit-field */
                add(t, "", 0, slot.alignment, slot.packed, slot.width);
            } else {
                size_t length = 0;
                const char *spelled =
                    tokens.files.identifiers.spelling(m.name - 1, &length);
                add(t, spelled, length, slot.alignment, slot.packed,
                    slot.width);
            }
            break;
        }
        case ClassStructSlot::Kind::VirtualBase:
            print(generated.get(), "__vbase", slot.ordinal);
            common::buffer_append(generated.get(), "", 1);
            add_generated(cc::ast_builder_type_array(c, byte, slot.size, true),
                          slot.alignment, false, -1);
            break;
        case ClassStructSlot::Kind::Empty:
            add(byte, "__empty", 7, 0, false, -1);
            break;
        }
    }
    bool no_data = plan.no_data;
    size_t at_name = 0;
    for (size_t i : generated_fields) {
        names[i] = generated.data() + at_name;
        lengths[i] = strlen(names[i]);
        at_name += lengths[i] + 1;
    }
    /* [dcl.align]: the class's alignment-specifiers, as C's aligned on
       the struct, not on a field: AAPCS64 passes an argument by the
       members' alignment alone */
    if (x.details().requested_alignment)
        cc::ast_builder_type_record_aligned(c, made,
                                            x.details().requested_alignment);
    c_fields[e] = fields.size();
    cc::ast_builder_type_record_complete(
        c, made, fields.data(), names.data(), lengths.data(), aligned.data(),
        packed.data(), widths.data(), fields.size());
    /* -g: what the lowering made up (padding, virtual bases' bytes) is no
       member; then each member says what it is */
    for (uint32_t f = 0; f < fields.size(); f++)
        cc::ast_builder_type_record_debug_kind(c, made, f, cc::AstDebugHidden,
                                               0);
    for (EntityIndex member : member_order) {
        const Entity &m = analysis.entity_table[member];
        int kind = cc::AstDebugPlain;
        cc::AstQualifiedType base = 0;
        if (m.base_subobject) {
            kind = cc::AstDebugBase;
            base = type(m.type, at);
        } else if (is_reference(m.type))
            kind = reference_debug_kind(m.type);
        cc::ast_builder_type_record_debug_kind(c, made, c_fields[member], kind,
                                               base);
        if (!m.base_subobject)
            cc::ast_builder_type_record_debug_type(c, made, c_fields[member],
                                                   debug_type(m.type, at));
    }
    debug_virtual_bases(e, made, at);
    const sema::Class described = analysis.class_of(e);
    for (sema::Field member : described.members()) {
        const Entity &m = analysis.entity_table[member];
        uint32_t f = c_fields[member];
        uint64_t bit_off = m.details().offset * 8;
        if (m.bit_field)
            bit_off = m.details().bit_offset;
        if (cc::ast_builder_type_record_bit_offset(c, made, f) != bit_off)
            cc::ast_builder_type_record_set_offset(c, made, f, bit_off);
    }
    auto whole_alignment = static_cast<uint32_t>(x.details().alignment);
    if (data_only)
        whole_alignment = 1;
    if (cc::ast_builder_type_size(c, made) != whole)
        cc::ast_builder_type_record_set_size(c, made, whole, whole_alignment);
    if (no_data)
        cc::ast_builder_type_record_no_data(c, made);
    if (!analysis.passes_in_registers(analysis.class_of(e)))
        /* [abi:calls]: "If the return type is a class type that is
           non-trivial for the purposes of calls, the caller passes an
           address as an implicit parameter" (x8 on AArch64), whatever its
           size */
        cc::ast_builder_type_record_in_memory(c, made);
    classes_in_progress--;
    /* the classes only a pointer named, now that no struct is half made */
    while (!classes_in_progress && !deferred_classes.empty()) {
        EntityIndex waiting = deferred_classes[deferred_classes.size() - 1];
        TokenIndex named = deferred_at[deferred_at.size() - 1];
        deferred_classes.resize(deferred_classes.size() - 1);
        deferred_at.resize(deferred_at.size() - 1);
        if (deferred_class[waiting])
            class_type(waiting, named);
    }
    return made;
}

/* the type a pointer or reference points to: a class not made yet while
   another class's struct is being made is declared only, so that a class
   reached through the pointer that has the one being made as a member
   sees it whole; it is made when the outermost class is, or where a
   value of it is needed */
cc::AstQualifiedType CTypeTable::pointee_type(QualifiedType t, TokenIndex at)
{
    const struct Type &r = record(t);
    if (!classes_in_progress || r.kind != Type::Kind::ClassType ||
        records[r.entity] ||
        analysis.entity_table[r.entity].kind != Entity::Kind::ClassType ||
        !analysis.entity_table[r.entity].details().size)
        return type(t, at);
    cc::AstQualifiedType made = class_tag(r.entity);
    deferred_class[r.entity] = 1;
    deferred_classes.append(r.entity);
    deferred_at.append(at);
    if (t.cv())
        made = cc::ast_builder_type_qualified(c, made, c_qualifiers(t.cv()));
    return made;
}

/* [impl.clang] a parameter or result whose convention is not implemented
   (passes_by_dropped_trivial_abi) is refused */
void CTypeTable::refuse_dropped_trivial_abi(QualifiedType t, TokenIndex at)
{
    if (drops_trivial_abi(t))
        fail("passing or returning a specialization that trivial_abi is "
             "dropped from for a base or member passed by address",
             at);
}

/* [abi:calls]: "If the parameter type is non-trivial for the purposes of
   calls, the caller must allocate space for a temporary and pass that
   temporary by reference" */
cc::AstQualifiedType CTypeTable::parameter_type(QualifiedType t, TokenIndex at)
{
    refuse_dropped_trivial_abi(t, at);
    if (passed_indirectly(t))
        return pointer_to(type(t, at));
    return type(t, at);
}

cc::AstQualifiedType CTypeTable::entity_type(EntityIndex e, TokenIndex at)
{
    const Entity &x = analysis.entity_table[e];
    if (indirect_parameter(e))
        return parameter_type(x.type, at);
    if (x.kind != Entity::Kind::Function || !x.nonstatic_member)
        return type(x.type, at);
    return member_function_type(member_object_type(analysis.function_of(e)),
                                x.type, at);
}

cc::AstQualifiedType CTypeTable::member_function_type(QualifiedType object,
                                                      QualifiedType function,
                                                      TokenIndex at)
{
    const struct Type &f = record(function);
    OwnedArray<cc::AstQualifiedType> parameters;
    parameters.append(pointer_to(type(object, at)));
    CheckedSpan<const QualifiedType> p =
        analysis.type_table.parameters(function.unqualified());
    for (uint32_t i = 0; i < f.parameter_count; i++)
        parameters.append(parameter_type(p[i], at));
    refuse_dropped_trivial_abi(f.operand, at);
    return cc::ast_builder_type_function(c, type(f.operand, at),
                                         parameters.data(),
                                         f.parameter_count + 1, f.variadic);
}

void CTypeTable::spelling(EntityIndex e, OwnedBuffer &out)
{
    uint32_t id = analysis.entity_table[e].name;
    if (!id)
        return;
    size_t length = 0;
    /* the identifier's number is the preprocessor's plus one */
    const char *s = tokens.files.identifiers.spelling(id - 1, &length);
    common::buffer_append(out.get(), s, length);
}

cc::AstQualifiedType CTypeTable::member_function_pointer_type()
{
    if (member_function_pair)
        return member_function_pair;
    std::array<cc::AstQualifiedType, 2> fields = {
        pointer_to(void_type), cc::ast_builder_type_ptrdiff(c)};
    std::array<const char *, 2> names = {"ptr", "adj"};
    std::array<size_t, 2> lengths = {3, 3};
    std::array<uint32_t, 2> aligned = {0, 0};
    std::array<uint8_t, 2> packed = {0, 0};
    std::array<int32_t, 2> widths = {-1, -1};
    member_function_pair = cc::ast_builder_type_record(c, "", 0, false);
    cc::ast_builder_type_record_complete(
        c, member_function_pair, fields.data(), names.data(), lengths.data(),
        aligned.data(), packed.data(), widths.data(), 2);
    return member_function_pair;
}

/* the namespaces around e, outermost first, "a::b", an unnamed one "?" */
void CTypeTable::debug_scope(EntityIndex e, common::Buffer *out) const
{
    EntityIndex around = analysis.entity_table[e].enclosing;
    while (around &&
           analysis.entity_table[around].kind != Entity::Kind::NamespaceEntity)
        around = analysis.entity_table[around].enclosing;
    if (!around)
        return;
    debug_scope(around, out);
    if (out->n)
        common::buffer_string_append(out, "::");
    const Entity &x = analysis.entity_table[around];
    if (!x.name) {
        common::buffer_string_append(out, "?");
        return;
    }
    size_t length = 0;
    const char *text = analysis.identifier_text(x.name, &length);
    common::buffer_append(out, text, length);
}

/* a class's or enumeration's name within its namespace: the classes around
   it, its identifier and, a specialization's, its template arguments */
void CTypeTable::debug_class_name(EntityIndex e, common::Buffer *out)
{
    const Entity x = analysis.entity_table[e];
    if (!x.enclosing.is_global() &&
        analysis.entity_table[x.enclosing].kind == Entity::Kind::ClassType) {
        debug_class_name(x.enclosing, out);
        common::buffer_string_append(out, "::");
    }
    uint32_t name = x.name;
    if (!name)
        name = x.details().linkage_name;
    if (!name)
        return;
    size_t length = 0;
    const char *text = analysis.identifier_text(name, &length);
    common::buffer_append(out, text, length);
    if (!x.instantiation)
        return;
    /* (arguments nesting one specialization again and again double the
       name at each level: past a bound they are left out) */
    constexpr size_t name_bound = 1 << 16;
    if (out->n > name_bound) {
        common::buffer_string_append(out, "<...>");
        return;
    }
    common::buffer_string_append(out, "<");
    bool first = true;
    uint32_t count =
        analysis.specialization_argument_count(analysis.declared_of(e));
    for (uint32_t i = 0; i < count; i++) {
        uint32_t elements = analysis.specialization_argument_elements(
            analysis.declared_of(e), i);
        bool pack = analysis.specialization_argument_is_pack(
            analysis.declared_of(e), i);
        for (uint32_t k = 0; k < elements; k++) {
            uint32_t element = 0;
            if (pack)
                element = k + 1;
            if (!first)
                common::buffer_string_append(out, ", ");
            first = false;
            if (analysis.specialization_argument_is_type(
                    analysis.declared_of(e), i, element))
                debug_type_name(analysis.specialization_argument(
                                    analysis.declared_of(e), i, element),
                                out);
            else if (analysis.specialization_argument_is_value(
                         analysis.declared_of(e), i, element))
                debug_value_name(analysis.specialization_argument(
                                     analysis.declared_of(e), i, element),
                                 analysis.specialization_argument_value(
                                     analysis.declared_of(e), i, element),
                                 out);
            else
                common::buffer_string_append(out, "?");
        }
    }
    common::buffer_string_append(out, ">");
}

/* a non-type template argument of integral type */
void CTypeTable::debug_value_name(QualifiedType t, uint64_t value,
                                  common::Buffer *out) const
{
    std::array<char, 24> text{};
    const struct Type &r = record(t);
    if (r.kind == Type::Kind::Fundamental &&
        r.fundamental == FundamentalType::Bool) {
        const char *word = "false";
        if (value)
            word = "true";
        common::buffer_string_append(out, word);
        return;
    }
    snprintf(text.data(), sizeof text, "%lld", static_cast<long long>(value));
    common::buffer_string_append(out, text.data());
}

/* a template argument's type; "?" for the kinds not spelled yet */
void CTypeTable::debug_type_name(QualifiedType t, common::Buffer *out)
{
    /* (a copy: naming an argument may make types, which moves the table) */
    const struct Type r = record(t);
    if (t.cv().has(cv_const))
        common::buffer_string_append(out, "const ");
    if (t.cv().has(cv_volatile))
        common::buffer_string_append(out, "volatile ");
    switch (r.kind) {
    case Type::Kind::Fundamental:
        common::buffer_string_append(out, fundamental_type_name(r.fundamental));
        break;
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration: {
        OwnedBuffer scope;
        debug_scope(r.entity, scope.get());
        if (scope.size()) {
            common::buffer_append(out, scope.data(), scope.size());
            common::buffer_string_append(out, "::");
        }
        debug_class_name(r.entity, out);
        break;
    }
    case Type::Kind::Pointer:
        debug_type_name(r.operand, out);
        common::buffer_string_append(out, " *");
        break;
    case Type::Kind::LvalueReference:
        debug_type_name(r.operand, out);
        common::buffer_string_append(out, " &");
        break;
    case Type::Kind::RvalueReference:
        debug_type_name(r.operand, out);
        common::buffer_string_append(out, " &&");
        break;
    default:
        common::buffer_string_append(out, "?");
        break;
    }
}

/* -g: every enumeration's enumerators, chained in declaration order, found
   in one pass over the entities when the first is asked for */
void CTypeTable::gather_enumerators()
{
    if (enumerators_gathered)
        return;
    enumerators_gathered = true;
    /* (backwards, so that each chain is in order) */
    for (auto i = analysis.entity_table.size(); i-- > 1;) {
        const Entity &y = analysis.entity_table[EntityIndex(i)];
        if (y.kind != Entity::Kind::Enumerator ||
            record(y.type).kind != Type::Kind::Enumeration)
            continue;
        EntityIndex of = record(y.type).entity;
        next_enumerator[EntityIndex(i)] = first_enumerator[of];
        first_enumerator[of] = EntityIndex(i);
    }
}

/* the enumeration as -g describes it (made once) */
cc::AstQualifiedType CTypeTable::debug_enum_type(sema::Enumeration enumeration,
                                                 TokenIndex at)
{
    EntityIndex e = enumeration.index();
    if (debug_enums[e])
        return debug_enums[e];
    const EnumProperties &known = enumeration.properties();
    cc::AstQualifiedType underlying = fundamental(known.underlying, at);
    gather_enumerators();
    OwnedArray<uint32_t> enumerators;
    for (EntityIndex i = first_enumerator[e]; i; i = next_enumerator[i]) {
        const Entity &y = analysis.entity_table[i];
        size_t length = 0;
        const char *text = analysis.identifier_text(y.name, &length);
        enumerators.append(cc::ast_builder_debug_enumerator(
            c, text, length, static_cast<int64_t>(y.value)));
    }
    OwnedBuffer name, scope;
    debug_class_name(e, name.get());
    debug_scope(e, scope.get());
    cc::AstQualifiedType made = cc::ast_builder_type_debug_enum(
        c, name.data(), name.size(), scope.data(), scope.size(), underlying,
        enumerators.data(), enumerators.size(), known.kind == EnumKind::Scoped);
    debug_enums[e] = made;
    return made;
}

/* the type -g says for t where C's lost an enumeration: of one, or a
   pointer, reference or array of one; 0 where C's says it all */
cc::AstQualifiedType CTypeTable::debug_type(QualifiedType t, TokenIndex at)
{
    if (!cc::ast_builder_debugging(c))
        return 0;
    const struct Type r = record(t);
    cc::AstQualifiedType made = 0;
    switch (r.kind) {
    case Type::Kind::Enumeration: {
        auto enumeration = analysis.enumeration_of(t);
        if (!enumeration)
            return 0;
        made = debug_enum_type(enumeration.value(), at);
        break;
    }
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        made = debug_type(r.operand, at);
        if (made)
            made = cc::ast_builder_type_pointer(c, made);
        break;
    case Type::Kind::Array:
        made = debug_type(r.operand, at);
        if (made)
            made = cc::ast_builder_type_array(c, made, r.bound, r.bound_known);
        break;
    default:
        break;
    }
    if (made && t.cv())
        made = cc::ast_builder_type_qualified(c, made, c_qualifiers(t.cv()));
    return made;
}

/* -g: where the direct virtual bases of the class e are: through its
   virtual table ([abi:vtable-components]: the offset of the i-th virtual
   base is 3 + i entries below the address point, virtual_base_address) */
void CTypeTable::debug_virtual_bases(EntityIndex e, cc::AstQualifiedType made,
                                     TokenIndex at)
{
    if (!cc::ast_builder_debugging(c))
        return;
    OwnedArray<uint32_t> pairs;
    const sema::Class with_bases = analysis.class_of(e);
    for (sema::Base base_index : with_bases.bases()) {
        const Entity b = analysis.entity_table[base_index];
        if (!b.virtual_base)
            continue;
        uint32_t index = vtable_layout.vbase_offset_index(
            analysis.class_of(e), analysis.base_class_of(base_index));
        if (!index)
            continue;
        pairs.append(type(b.type, at));
        pairs.append(index * 8);
    }
    if (!pairs.empty())
        cc::ast_builder_type_record_debug_virtual_bases(c, made, pairs.data(),
                                                        pairs.size() / 2);
}

void CTypeTable::cover_tables()
{
    size_t n = analysis.entity_table.size();
    cover(records, n);
    cover(data_records, n);
    cover(debug_enums, n);
    cover(first_enumerator, n);
    cover(next_enumerator, n);
    cover(variable_arrays, analysis.type_table.size());
    cover(c_fields, n);
    cover(deferred_class, n);
    cover(tail_reused, n);
}

} // namespace cplusplus
