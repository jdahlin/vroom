/* debug-names.cpp: -g: how a debugger is told a class and an entity's scope: the class's name
   with its template arguments spelled, and the namespaces around it (lower-internal.h;
   doc/PLAN-debuginfo.md D4b) */
#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus::lowering
{

/* the namespaces around e, outermost first, "a::b", an unnamed one "?" */
void CLowering::debug_scope(EntityIndex e, common::Buffer *out) const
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
void CLowering::debug_class_name(EntityIndex e, common::Buffer *out)
{
    const Entity x = analysis.entity_table[e];
    if (x.enclosing &&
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
    uint32_t count = analysis.specialization_argument_count(e);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t elements = analysis.specialization_argument_elements(e, i);
        bool pack = analysis.specialization_argument_is_pack(e, i);
        for (uint32_t k = 0; k < elements; k++) {
            uint32_t element = 0;
            if (pack)
                element = k + 1;
            if (!first)
                common::buffer_string_append(out, ", ");
            first = false;
            if (analysis.specialization_argument_is_type(e, i, element))
                debug_type_name(analysis.specialization_argument(e, i, element),
                                out);
            else if (analysis.specialization_argument_is_value(e, i, element))
                debug_value_name(
                    analysis.specialization_argument(e, i, element),
                    analysis.specialization_argument_value(e, i, element), out);
            else
                common::buffer_string_append(out, "?");
        }
    }
    common::buffer_string_append(out, ">");
}

/* a non-type template argument of integral type */
void CLowering::debug_value_name(QualifiedType t, uint64_t value,
                                 common::Buffer *out) const
{
    std::array<char, 24> text;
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
void CLowering::debug_type_name(QualifiedType t, common::Buffer *out)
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
void CLowering::gather_enumerators()
{
    if (enumerators_gathered)
        return;
    enumerators_gathered = true;
    /* (backwards, so that each chain is in order) */
    for (auto i = static_cast<uint32_t>(analysis.entity_table.size());
         i-- > 1;) {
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
cc::AstQualifiedType CLowering::debug_enum_type(sema::Enum enumeration,
                                                TokenIndex at)
{
    EntityIndex e = enumeration.as_scope();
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
        enumerators.data(), static_cast<uint32_t>(enumerators.size()),
        known.scoped);
    debug_enums[e] = made;
    return made;
}

/* the type -g says for t where C's lost an enumeration: of one, or a
   pointer, reference or array of one; 0 where C's says it all */
cc::AstQualifiedType CLowering::debug_type(QualifiedType t, TokenIndex at)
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
void CLowering::debug_virtual_bases(EntityIndex e, cc::AstQualifiedType made,
                                    TokenIndex at)
{
    if (!cc::ast_builder_debugging(c))
        return;
    const Entity x = analysis.entity_table[e];
    OwnedArray<uint32_t> pairs;
    for (EntityIndex base_index : analysis.bases_of(x)) {
        const Entity b = analysis.entity_table[base_index];
        if (!b.virtual_base)
            continue;
        const DynamicClass *d = analysis.dynamic_of(e);
        EntityIndex base = record(b.type).entity;
        uint32_t index = 0;
        while (d && index < d->vbase_entry_count &&
               analysis.vbase_entries[d->first_vbase_entry + index] != base)
            index++;
        if (!d || index == d->vbase_entry_count)
            continue;
        pairs.append(type(b.type, at));
        pairs.append((3 + index) * 8);
    }
    if (!pairs.empty())
        cc::ast_builder_type_record_debug_virtual_bases(
            c, made, pairs.data(), static_cast<uint32_t>(pairs.size() / 2));
}

} // namespace cplusplus::lowering
