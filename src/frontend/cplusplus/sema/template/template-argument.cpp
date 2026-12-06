/*
 * template-argument.cpp: template arguments ([temp.arg]): which types a
 * non-type template-parameter may have ([temp.param]/6), each argument checked
 * against its parameter (type, non-type, template), the default
 * template-arguments, and the parameters' names bound to the arguments.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [temp.param]/6: "A non-type template-parameter shall have one of the
 * following (possibly cv-qualified) types: a structural type (see below),
 * a type that contains a placeholder type, or a placeholder for a deduced
 * class type."  Of /7's structural types, those with rules here: integral
 * and enumeration types, std::nullptr_t, pointers to objects and
 * functions, pointers to members, lvalue references to them (no placeholder: auto is
 * [dcl.spec.auto]'s).
 */
/* P1907R1 (C++20): a non-type template-parameter of class type; before
   C++20 [temp.param]/4 has no class types ("a non-type template parameter
   cannot have type 'struct x' before C++20", clang) */
bool semantic_analysis::class_parameter_before_cxx20(qualified_type t) const
{
    return type_table[t.unqualified()].kind == type::Kind::class_type &&
           tokens.files.behavior.edition < standard_edition::cplusplus_20;
}

bool semantic_analysis::structural_parameter_type(qualified_type t) const
{
    const struct type &r = type_table[t.unqualified()];
    if (is_integral(t) || r.kind == type::Kind::enumeration)
        return true;
    if (r.kind == type::Kind::fundamental)
        return r.fundamental == fundamental_type::std_nullptr_t;
    if (r.kind == type::Kind::pointer_to_member)
        return true;
    if (r.kind == type::Kind::class_type)
        return !class_parameter_before_cxx20(t) && structural_class(r.entity);
    /* [temp.param]/6: "a structural type is ... an lvalue reference type"
       or a scalar type: a pointer or an lvalue reference to any type */
    return r.kind == type::Kind::pointer ||
           r.kind == type::Kind::lvalue_reference;
}

/* [temp.param]/6: why a non-type template-parameter is not one this
   analysis takes (its decl-specifiers, or a type that is not structural
   or not handled yet), as the reason its refusal reports */
const char *
semantic_analysis::parameter_refusal_reason(qualified_type t,
                                            const specified &sp) const
{
    if (sp.typedef_)
        return "parameter has decl-specifier typedef";
    if (sp.static_)
        return "parameter has decl-specifier static";
    if (sp.extern_)
        return "parameter has decl-specifier extern";
    if (sp.constexpr_)
        return "parameter has decl-specifier constexpr";
    if (sp.inline_)
        return "parameter has decl-specifier inline";
    if (sp.gnu_flags.without(GnuFlag::default_visibility))
        return "parameter has a GNU decl-specifier";
    const struct type &r = type_table[t.unqualified()];
    if (is_floating(t))
        return "parameter type floating-point";
    switch (r.kind) {
    case type::Kind::class_type:
        return "parameter type class type";
    case type::Kind::pointer_to_member:
        return "parameter type pointer to member";
    case type::Kind::rvalue_reference:
        return "parameter type rvalue reference";
    case type::Kind::array:
        return "parameter type array";
    case type::Kind::function:
        return "parameter type function";
    default:
        return "parameter type other";
    }
}

/* a non-type argument that is an object's or function's address (a
   pointer or reference parameter's) rather than a value */
bool semantic_analysis::address_parameter_type(qualified_type t) const
{
    type::Kind k = type_table[t.unqualified()].kind;
    return k == type::Kind::pointer || k == type::Kind::lvalue_reference;
}

/* [temp.dep.type]/9: a pack bound to the arguments of a specialization
   (make_bound_pack) one of which names a dependent type, as when an alias
   template is used with an enclosing template's parameters */
bool semantic_analysis::bound_pack_is_dependent(entity_index e) const
{
    const entity &p = entity_table[e];
    if (p.kind != entity::Kind::pack)
        return false;
    for (uint32_t i = 0; i < p.member_count; i++) {
        const entity &x = entity_table[pack_elements[p.value + i]];
        if (x.kind == entity::Kind::typedef_name &&
            depends_on_template_parameter(x.type))
            return true;
    }
    return false;
}

/* [temp.arg.template]/1: the name of the class or alias template a
   template_name argument gives, or none */
entity_index
semantic_analysis::template_name_of_argument(const template_argument &a) const
{
    entity_index e = entity_index_in(a.value);
    if (!e)
        return {};
    for (uint32_t r = template_record(e).number(); r;
         r = templates_by_entity.after(r)) {
        const function_template &t =
            function_templates[template_ref::from_number(r)];
        if (t.entity == e && (t.is_class || t.is_alias) && !t.primary)
            return t.name;
    }
    return 0;
}

/* the kind of the entity a non-type argument of type t, not of class type,
   binds a name to: an enumerator's for a value; for an address or null
   pointer, an entity of kind none, whose uses are address_parameter's or
   another template-argument's (template_argument_for) */
entity::Kind
semantic_analysis::value_argument_entity_kind(qualified_type t) const
{
    const struct type &r = type_table[t.unqualified()];
    if (address_parameter_type(t) || r.kind == type::Kind::pointer_to_member ||
        (r.kind == type::Kind::fundamental &&
         r.fundamental == fundamental_type::std_nullptr_t))
        return entity::Kind::none;
    return entity::Kind::enumerator;
}

/* the parameter's name in scope as its argument: [temp.arg.type]'s type,
   or [temp.arg.nontype]'s value, a prvalue ([temp.param]/8) that
   enumerator_value gives as an enumerator's */
void semantic_analysis::bind_template_argument(entity_index scope,
                                               entity_index parameter,
                                               const template_argument &a)
{
    uint32_t name = entity_table[parameter].name;
    if (a.kind == template_argument::kind_t::pack && !name)
        return;
    if (a.kind == template_argument::kind_t::pack) {
        /* [temp.variadic]/1: a pack of its elements' names */
        owned_array<entity_index> elements;
        for (uint32_t k = 0; k < a.count; k++) {
            const template_argument x = pack_arguments[a.value + k];
            entity_index e = 0;
            if (x.kind == template_argument::kind_t::value &&
                x.template_entity && x.count != UINT32_MAX) {
                /* a value-dependent element: the parameter it names, as
                   for an argument that is no pack (InState<kFrom> through
                   an alias whose pack is expanded: the element stays
                   kFrom, not a constant of its position) */
                elements.append(x.template_entity);
                continue;
            }
            if (x.kind == template_argument::kind_t::value &&
                type_table[x.type.unqualified()].kind ==
                    type::Kind::class_type) {
                elements.append(entity_index_in(x.value));
                continue;
            } else if (x.kind == template_argument::kind_t::value) {
                e = entity_table.make(value_argument_entity_kind(x.type), name,
                                      scope);
                entity_table[e].value = x.value;
            } else if (x.kind == template_argument::kind_t::type) {
                e = entity_table.make(entity::Kind::typedef_name, name, scope);
            } else if (x.kind == template_argument::kind_t::template_name &&
                       x.template_entity) {
                elements.append(x.template_entity);
                continue;
            } else if (x.kind == template_argument::kind_t::template_name) {
                /* [temp.arg.template]/1: the class or alias template's
                   name, as a parameter's that is no pack */
                if (entity_index named = template_name_of_argument(x))
                    elements.append(named);
                continue;
            } else if (x.kind == template_argument::kind_t::pack &&
                       x.count == UINT32_MAX && x.template_entity) {
                /* a partial specialization's own pack parameter bound to
                   itself during substitute_specialization */
                entity_table.bind(scope, name, x.template_entity);
                return;
            } else {
                /* (a value-dependent element: not made) */
                continue;
            }
            entity_table[e].type = x.type;
            entity_table[e].defined = true;
            entity_table[e].argument_bound = true;
            elements.append(e);
        }
        entity_index bound_pack =
            make_bound_pack(scope, name, {elements.data(), elements.size()});
        /* (the parameter's position plus one, for the mangler:
           collect_written_bindings) */
        entity_table[bound_pack].first_member =
            static_cast<uint32_t>(entity_table[parameter].value) + 1;
        return;
    }
    if (!name)
        return;
    if (a.template_entity) {
        /* a value-dependent argument: the parameter it names */
        entity_table.bind(scope, name, a.template_entity);
        return;
    }
    if (a.kind == template_argument::kind_t::template_name) {
        /* [temp.arg.template]: the class or alias template's name */
        if (entity_index named = template_name_of_argument(a)) {
            entity_table.bind(scope, name, named);
            if (is_template_template_parameter(parameter))
                bound_template_templates.append(
                    {.name = name, .target = named, .parameter = parameter});
        }
        return;
    }
    entity_index e = 0;
    const struct type &at = type_table[a.type.unqualified()];
    if (a.kind == template_argument::kind_t::value &&
        at.kind == type::Kind::class_type) {
        /* [temp.param]/8: the name denotes the template parameter object */
        entity_table.bind(scope, name, entity_index_in(a.value));
        return;
    }
    if (a.kind == template_argument::kind_t::value) {
        e = entity_table.make(value_argument_entity_kind(a.type), name, scope);
        entity_table[e].value = a.value;
    } else {
        e = entity_table.make(entity::Kind::typedef_name, name, scope);
    }
    entity_table[e].type = a.type;
    entity_table[e].defined = true;
    entity_table[e].argument_bound = true;
    entity_table.bind(scope, name, e);
}

size_t semantic_analysis::argument_scope_slot(uint32_t hash,
                                              uint32_t first_word,
                                              uint32_t words) const
{
    size_t mask = argument_scope_slots.size() - 1;
    size_t i = hash & mask;
    for (; argument_scope_slots[i]; i = (i + 1) & mask) {
        const argument_scope_record &r =
            argument_scopes[argument_scope_slots[i] - 1];
        if (r.hash == hash && r.words == words &&
            memcmp(argument_scope_keys.data() + r.first_word,
                   argument_scope_keys.data() + first_word,
                   words * sizeof(uint64_t)) == 0)
            break;
    }
    return i;
}

void semantic_analysis::grow_argument_scopes()
{
    size_t size = 64;
    if (!argument_scope_slots.empty())
        size = argument_scope_slots.size() * 2;
    argument_scope_slots.resize(size);
    for (uint32_t &slot : argument_scope_slots)
        slot = 0;
    for (uint32_t n = 0; n < argument_scopes.size(); n++) {
        size_t i = argument_scopes[n].hash & (size - 1);
        while (argument_scope_slots[i])
            i = (i + 1) & (size - 1);
        argument_scope_slots[i] = n + 1;
    }
}

entity_index semantic_analysis::argument_scope(
    uint32_t first, uint32_t count, const template_argument *arguments,
    entity_index outer, checked_span<const entity_index> forwarded)
{
    auto first_word = static_cast<uint32_t>(argument_scope_keys.size());
    argument_scope_keys.append(static_cast<uint64_t>(first) << 32 | count);
    argument_scope_keys.append(outer.index());
    /* a template template-argument's binding is recorded each time it is
       made (bound_template_templates): its scope is not shared */
    bool shared = true;
    for (uint32_t i = 0; i < count; i++) {
        const template_argument &a = arguments[i];
        uint64_t instead = 0;
        if (!forwarded.empty())
            instead = forwarded[i].index();
        if (a.kind == template_argument::kind_t::template_name)
            shared = false;
        argument_scope_keys.append(static_cast<uint64_t>(a.kind) |
                                   static_cast<uint64_t>(a.count) << 8);
        argument_scope_keys.append(static_cast<uint64_t>(a.type.cv().raw())
                                       << 32 |
                                   a.type.unqualified().index());
        argument_scope_keys.append(a.value);
        argument_scope_keys.append(a.template_entity.index() | instead << 32);
    }
    uint32_t words =
        static_cast<uint32_t>(argument_scope_keys.size()) - first_word;
    uint32_t hash = common::hash_bytes(
        object_bytes(argument_scope_keys.data() + first_word),
        words * sizeof(uint64_t));
    if (shared) {
        if (argument_scopes.size() * 2 >= argument_scope_slots.size())
            grow_argument_scopes();
        if (uint32_t found = argument_scope_slots[argument_scope_slot(
                hash, first_word, words)]) {
            argument_scope_keys.resize(first_word);
            return argument_scopes[found - 1].scope;
        }
    }
    entity_index scope = entity_table.make(entity::Kind::block_scope, 0, outer);
    for (uint32_t i = 0; i < count; i++) {
        entity_index parameter = template_parameter_entities[first + i];
        if (!forwarded.empty() && forwarded[i]) {
            entity_table.bind(scope, entity_table[parameter].name,
                              forwarded[i]);
            continue;
        }
        bind_template_argument(scope, parameter, arguments[i]);
    }
    if (shared) {
        /* (found again: binding the arguments may have grown the table) */
        size_t slot = argument_scope_slot(hash, first_word, words);
        argument_scopes.append({.first_word = first_word,
                                .words = words,
                                .hash = hash,
                                .scope = scope});
        argument_scope_slots[slot] =
            static_cast<uint32_t>(argument_scopes.size());
    } else {
        argument_scope_keys.resize(first_word);
    }
    return scope;
}

/* a dependent_value's code for a relational or equality operator
   (dependent_value_entity, dependent_value_operators); 0 for another */
static uint64_t dependent_comparison_value(SyntaxElement op)
{
    for (const auto &x : dependent_value_operators)
        if (x.form != dependent_value_form::logical_and &&
            x.form != dependent_value_form::logical_or && op.is(x.op))
            return dependent_value_code(x.form);
    return 0;
}

/* whether dependent value e is the one of an expression's structure
   (dependent_value_entity: expression_structure, one entity per structure,
   [temp.over.link]/5), not one of the forms keyed otherwise (sizeof(T) by
   its type) nor one made fresh for an expression kept only as written */
bool semantic_analysis::structured_dependent_value(entity_index e)
{
    if (entity_table[e].value)
        return false;
    for (entity_index d : dependent_values_like(0, entity_table[e].name))
        if (d == e)
            return true;
    return false;
}

static size_t dependent_value_bucket(uint64_t value, uint32_t name)
{
    uint64_t h = (value ^ (static_cast<uint64_t>(name) << 40) ^ name) *
                 0x9E3779B97F4A7C15u;
    return h >> 48;
}

semantic_analysis::dependent_value_range
semantic_analysis::dependent_values_like(uint64_t value, uint32_t name)
{
    dependent_values_by_key.update(dependent_values, [&](entity_index e) {
        return dependent_value_bucket(entity_table[e].value,
                                      entity_table[e].name);
    });
    return {.chains = dependent_values_by_key,
            .values = dependent_values,
            .head = dependent_values_by_key.first(
                dependent_value_bucket(value, name))};
}

static size_t dependent_value_typed_bucket(uint64_t value, uint32_t name,
                                           qualified_type type)
{
    uint64_t h = (value ^ (static_cast<uint64_t>(name) << 40) ^ name ^
                  (static_cast<uint64_t>(type.bits) << 20)) *
                 0x9E3779B97F4A7C15u;
    return h >> 48;
}

semantic_analysis::dependent_value_range
semantic_analysis::dependent_values_typed(uint64_t value, uint32_t name,
                                          qualified_type type)
{
    dependent_values_by_type.update(dependent_values, [&](entity_index e) {
        return dependent_value_typed_bucket(
            entity_table[e].value, entity_table[e].name, entity_table[e].type);
    });
    return {.chains = dependent_values_by_type,
            .values = dependent_values,
            .head = dependent_values_by_type.first(
                dependent_value_typed_bucket(value, name, type))};
}

/* what [abi:mangle.template-arg] spells of a value-dependent argument
   (entity::Kind::dependent_value): [!] Q<args>::name, Q unqualified as
   written (clang mangles the qualifier as written) */
entity_index semantic_analysis::dependent_value_entity(SyntaxElement written)
{
    entity_index e = dependent_value_structure(written);
    /* (no structure above: the expression as written, with the names an
       alias template's instantiation bound in it, which mangling spells
       ([abi:expressions]): a dependent_written type the entity's) */
    if (!entity_table[e].value && !entity_table[e].type.unqualified() &&
        !written.is_token())
        entity_table[e].type = qualified_type::make(
            dependent_written_type(written, true), cv_none);
    /* [temp.over.link]/5: an expression naming a non-type template
       parameter that has no structure above (I + 1) is equivalent to
       another of the same structure (expression_structure): one entity */
    if (entity_table[e].value || entity_table[e].details().expression ||
        written.is_token())
        return e;
    /* (... and one naming a type parameter alone, C::is_const: two
       spellings of ref<C, C::is_const> are one type, as clang's canonical
       types are ([impl.clang]), which mangling substitutes and deduction takes as one;
       not marked as an expression of a non-type parameter, which a
       partial specialization cannot deduce) */
    bool of_value = value_parameter_in(written) != entity_index();
    if (!of_value &&
        !names_dependent_entity(first_token(written), written.end_token()))
        return e;
    uint32_t structure = expression_structure(written);
    /* (one of a type parameter's: one entity per structure and spelling,
       for the spelling is what mangling writes, the type parameter by its
       name in the template being mangled (sizeof...(Args) of one template
       and sizeof...(_Tp) of another are one structure); entities of one
       structure are equivalent all the same (same_dependent_structure)) */
    entity_index d = expression_nodes[structure].dependent_value;
    if (d && (of_value || entity_table[d].type == entity_table[e].type))
        return d;
    if (d) {
        for (entity_index o : dependent_values_like(0, structure))
            if (!entity_table[o].value && entity_table[o].name == structure &&
                entity_table[o].type == entity_table[e].type)
                return o;
    }
    if (of_value)
        entity_table.set(entity_table[e], &entity_details::expression,
                         structure);
    entity_table[e].name = structure;
    if (!d)
        expression_nodes[structure].dependent_value = e;
    dependent_values.append(e);
    return e;
}

/* whether dependent values e and f, of expression structures
   (structured_dependent_value), are of one structure ([temp.over.link]/5:
   equivalent) */
bool semantic_analysis::same_dependent_structure(entity_index e,
                                                 entity_index f) const
{
    return entity_table[e].name == entity_table[f].name;
}

entity_index semantic_analysis::dependent_value_structure(SyntaxElement written)
{
    while (written.is(syntax_kind::primary_expression) && written.size() == 3 &&
           written[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
           written[2].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        written = written[1];
    /* [expr.prim.fold]/2: ( pattern && ... ) over a pack an alias
       template's instantiation bound: pattern(e0) && (pattern(e1) && ...),
       the elements' own value-dependent expressions (likewise ||) */
    if (written.is(syntax_kind::fold_expression) && written.size() == 5 &&
        written[3].is(preprocessing_op_or_punc::ELLIPSIS) &&
        (written[2].is(preprocessing_op_or_punc::AMPERSAND_AMPERSAND) ||
         written[2].is(preprocessing_op_or_punc::BAR_BAR))) {
        uint64_t code = dependent_value_code(dependent_value_form::logical_and);
        if (written[2].is(preprocessing_op_or_punc::BAR_BAR))
            code = dependent_value_code(dependent_value_form::logical_or);
        SyntaxElement pattern = written[1];
        uint32_t times = 0;
        bool own = false;
        entity_index none =
            entity_table.make(entity::Kind::dependent_value, 0, 0);
        if (!expansion_count(first_token(pattern), pattern.end_token(), times,
                             own) ||
            own || times < 2)
            return none;
        owned_array<entity_index> parts;
        for (uint32_t k = 0; k < times; k++) {
            expansion_scope scope(*this, true, k);
            entity_index part = dependent_value_entity(pattern);
            if (!entity_table[part].value)
                return none;
            parts.append(part);
        }
        entity_index acc = parts[times - 1];
        for (uint32_t k = times - 1; k-- > 0;) {
            entity_index found = 0;
            for (entity_index d : dependent_values_like(code, acc.index()))
                if (entity_table[d].value == code &&
                    entity_table[d].enclosing == parts[k] &&
                    entity_table[d].name == acc.index())
                    found = d;
            if (!found) {
                found = entity_table.make(entity::Kind::dependent_value, 0, 0);
                entity_table[found].enclosing = parts[k];
                entity_table[found].name = acc.index();
                entity_table[found].value = code;
                dependent_values.append(found);
            }
            acc = found;
        }
        return acc;
    }
    entity_index e = entity_table.make(entity::Kind::dependent_value, 0, 0);
    uint64_t binary = 0;
    if (written.size() == 3) {
        if (written.is(syntax_kind::logical_and_expression))
            binary = dependent_value_code(dependent_value_form::logical_and);
        else if (written.is(syntax_kind::logical_or_expression))
            binary = dependent_value_code(dependent_value_form::logical_or);
        else if (written.is(syntax_kind::relational_expression) ||
                 written.is(syntax_kind::equality_expression))
            binary = dependent_comparison_value(written[1]);
    }
    if (binary) {
        entity_index lhs = dependent_value_entity(written[0]);
        entity_index rhs = dependent_value_entity(written[2]);
        if (!entity_table[lhs].value || !entity_table[rhs].value)
            return e;
        for (entity_index d : dependent_values_like(binary, rhs.index()))
            if (entity_table[d].value == binary &&
                entity_table[d].enclosing == lhs &&
                entity_table[d].name == rhs.index())
                return d;
        entity_table[e].enclosing = lhs;
        entity_table[e].name = rhs.index();
        entity_table[e].value = binary;
        dependent_values.append(e);
        return e;
    }
    if (written.is(syntax_kind::unary_expression) && written.size() == 4 &&
        written[0].is(standard_keyword::sizeof_) &&
        written[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
        written[3].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        size_t unsupported_before = unsupported.size();
        qualified_type t;
        analysis_result r = type_id(written[2]).into(t);
        unsupported.resize(unsupported_before);
        if (r != analysis_result::well_formed)
            return e;
        for (entity_index d : dependent_values_like(
                 dependent_value_code(dependent_value_form::sizeof_type), 0))
            if (entity_table[d].value ==
                    dependent_value_code(dependent_value_form::sizeof_type) &&
                entity_table[d].type == t)
                return d;
        entity_table[e].type = t;
        entity_table[e].value =
            dependent_value_code(dependent_value_form::sizeof_type);
        dependent_values.append(e);
        return e;
    }
    if (written.is_token()) {
        owned_buffer sp;
        token_spelling(written.token(), sp.get());
        uint64_t n = 0;
        bool ok = sp.size() > 0 && sp.size() <= 9;
        for (size_t i = 0; i < sp.size() && ok; i++) {
            if (sp.data()[i] < '0' || sp.data()[i] > '9')
                ok = false;
            else
                n = n * 10 + static_cast<uint64_t>(sp.data()[i] - '0');
        }
        if (ok) {
            auto v = static_cast<uint32_t>(n);
            for (entity_index d : dependent_values_like(
                     dependent_value_code(
                         dependent_value_form::integer_literal),
                     v))
                if (entity_table[d].value ==
                        dependent_value_code(
                            dependent_value_form::integer_literal) &&
                    entity_table[d].name == v)
                    return d;
            entity_table[e].name = v;
            entity_table[e].value =
                dependent_value_code(dependent_value_form::integer_literal);
            dependent_values.append(e);
            return e;
        }
    }
    if (written.is(syntax_kind::postfix_expression) && written.size() == 3 &&
        written[0].is(syntax_kind::qualified_id) &&
        written[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
        written[2].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        SyntaxElement qid = written[0];
        if (qid.size() == 2 && qid[0].is(syntax_kind::nested_name_specifier) &&
            qid[0].size() == 2 && qid[0][0].is_identifier() &&
            qid[1].is_identifier()) {
            lookup_result lx = lookup_unqualified(
                tokens.identifier(qid[0][0].token()), lookup_filter::any);
            if (lx.entity &&
                entity_table[lx.entity].kind == entity::Kind::typedef_name) {
                qualified_type t = entity_table[lx.entity].type;
                uint32_t name = tokens.identifier(qid[1].token());
                for (entity_index d : dependent_values_like(
                         dependent_value_code(
                             dependent_value_form::member_call),
                         name))
                    if (entity_table[d].value ==
                            dependent_value_code(
                                dependent_value_form::member_call) &&
                        entity_table[d].type == t &&
                        entity_table[d].name == name)
                        return d;
                entity_table[e].type = t;
                entity_table[e].name = name;
                entity_table[e].value =
                    dependent_value_code(dependent_value_form::member_call);
                dependent_values.append(e);
                return e;
            }
        }
    }
    /* Q<args>::template f<args>(): [abi:expressions]' call of an
       <unresolved-name>, Q the qualifier's class (libc++'s
       __check_pair_construction<_T1, _T2>::template
       __is_pair_constructible<_U1, _U2>()) */
    if (written.is(syntax_kind::postfix_expression) && written.size() == 3 &&
        written[0].is(syntax_kind::qualified_id) &&
        written[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
        written[2].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        SyntaxElement qid = written[0];
        SyntaxElement member = qid[qid.size() - 1];
        if ((qid.size() == 2 ||
             (qid.size() == 3 && qid[1].is(standard_keyword::template_))) &&
            qid[0].is(syntax_kind::nested_name_specifier) &&
            qid[0].size() == 2 &&
            qid[0][0].is(syntax_kind::simple_template_id) &&
            member.is(syntax_kind::simple_template_id) &&
            member[0].is_identifier()) {
            size_t unsupported_before = unsupported.size();
            type_index q = 0;
            analysis_result r = template_type(qid[0][0], 0, false, q);
            unsupported.resize(unsupported_before);
            owned_array<qualified_type> arguments;
            if (r != analysis_result::well_formed ||
                (type_table[q].kind != type::Kind::class_type &&
                 type_table[q].kind != type::Kind::dependent) ||
                !written_type_arguments(member, arguments))
                return e;
            /* [impl.clang] an alias template as Q is mangled by its name
               and arguments as written: the expression is kept as written */
            entity_index named = type_table[q].entity;
            if (!named || entity_table[named].name !=
                              tokens.identifier(qid[0][0][0].token()))
                return e;
            qualified_type type = qualified_type::make(q, cv_none);
            uint32_t name = tokens.identifier(member[0].token());
            for (entity_index d : dependent_values_like(
                     dependent_value_code(
                         dependent_value_form::member_template_call),
                     name)) {
                const entity &x = entity_table[d];
                if (x.value !=
                        dependent_value_code(
                            dependent_value_form::member_template_call) ||
                    x.type != type || x.name != name ||
                    x.member_count != arguments.size())
                    continue;
                bool same = true;
                for (uint32_t i = 0; i < x.member_count; i++)
                    if (!(dependent_value_arguments[x.first_member + i] ==
                          arguments[i]))
                        same = false;
                if (same)
                    return d;
            }
            entity_table[e].type = type;
            entity_table[e].name = name;
            entity_table[e].value = dependent_value_code(
                dependent_value_form::member_template_call);
            entity_table[e].first_member =
                static_cast<uint32_t>(dependent_value_arguments.size());
            entity_table[e].member_count =
                static_cast<uint32_t>(arguments.size());
            for (qualified_type a : arguments) {
                dependent_value_arguments.append(a);
                dependent_value_template_names.append(entity_index{});
            }
            dependent_values.append(e);
            return e;
        }
    }
    bool negated = false;
    if (written.is(syntax_kind::unary_expression) && written.size() == 2 &&
        written[0].is(preprocessing_op_or_punc::EXCLAMATION)) {
        negated = true;
        written = written[1];
    }
    /* an alias template's parameter bound to such an argument: that
       argument */
    if (!negated && written.is_token() && written.is_identifier()) {
        lookup_result x = lookup_unqualified(tokens.identifier(written.token()),
                                             lookup_filter::any);
        if (x.entity &&
            entity_table[x.entity].kind == entity::Kind::dependent_value)
            return x.entity;
    }
    if (written.is(syntax_kind::simple_template_id))
        return dependent_variable_specialization(written, e, negated);
    if (!written.is(syntax_kind::qualified_id) || written.size() != 2)
        return e;
    SyntaxElement qualifier = written[0];
    SyntaxElement member = written[1];
    if (!qualifier.is(syntax_kind::nested_name_specifier))
        return e;
    /* ns::v<args> */
    if (qualifier.size() == 2 && qualifier[0].is_identifier() &&
        member.is(syntax_kind::simple_template_id)) {
        lookup_result ns = lookup_unqualified(
            tokens.identifier(qualifier[0].token()), lookup_filter::any);
        if (ns.entity &&
            entity_table[ns.entity].kind == entity::Kind::namespace_entity)
            return dependent_variable_specialization(member, e, negated,
                                                     ns.entity);
        return e;
    }
    entity_index ns_scope = 0;
    uint32_t ns_depth = 0;
    SyntaxElement spec_node;
    /* the template-id's position in the qualifier, and the name of one
       member class (C<args>::type::name) between it and the member */
    size_t spec_at = 0;
    uint32_t level = 0;
    if (qualifier.size() >= 2)
        spec_at = qualifier.size() - 2;
    if (qualifier.size() >= 4 &&
        qualifier[static_cast<uint32_t>(spec_at)].is_identifier() &&
        qualifier[static_cast<uint32_t>(spec_at - 2)].is(
            syntax_kind::simple_template_id)) {
        level = tokens.identifier(
                    qualifier[static_cast<uint32_t>(spec_at)].token()) +
                1;
        spec_at -= 2;
    }
    if (qualifier.size() >= 2 && qualifier[static_cast<uint32_t>(spec_at)].is(
                                     syntax_kind::simple_template_id)) {
        uint32_t qi = 0;
        bool qualified = false;
        if (qualifier[0].is(preprocessing_op_or_punc::COLON_COLON)) {
            qi = 1;
            qualified = true;
        }
        entity_index scope = 0;
        while (qi < spec_at) {
            if (!qualifier[qi].is_identifier())
                return e;
            lookup_result ns;
            if (qualified)
                ns = lookup_qualified(scope,
                                      tokens.identifier(qualifier[qi].token()),
                                      lookup_filter::any);
            else
                ns =
                    lookup_unqualified(tokens.identifier(qualifier[qi].token()),
                                       lookup_filter::any);
            if (!ns.entity ||
                entity_table[ns.entity].kind != entity::Kind::namespace_entity)
                return e;
            scope = ns.entity;
            qualified = true;
            ns_depth++;
            qi += 2;
        }
        ns_scope = scope;
        spec_node = qualifier[static_cast<uint32_t>(spec_at)];
    } else {
        return e;
    }
    if (!member.is_token() ||
        tokens[member.token()].kind != token_kind::identifier)
        return e;
    /* (its own unsupported records: the argument stays value-dependent) */
    size_t unsupported_before = unsupported.size();
    type_index q = 0;
    analysis_result r = template_type(spec_node, ns_scope, ns_scope != 0, q);
    unsupported.resize(unsupported_before);
    /* (an alias template's specialization: clang mangles the qualifier
       as written, the alias's name and arguments) */
    uint32_t alias = 0;
    owned_array<qualified_type> alias_arguments;
    owned_array<entity_index> alias_template_names;
    if (r == analysis_result::well_formed && !level &&
        spec_node[0].is_identifier()) {
        lookup_result found;
        uint32_t id = tokens.identifier(spec_node[0].token());
        if (ns_scope)
            found = lookup_qualified(ns_scope, id, lookup_filter::any);
        else
            found = lookup_unqualified(id, lookup_filter::any);
        entity_index held = found.entity;
        if (!held)
            held = found.unknown_entity;
        if (held && alias_template_of(held) &&
            written_type_arguments(spec_node, alias_arguments,
                                   &alias_template_names))
            alias = id + 1;
    }
    if (r == analysis_result::well_formed && alias &&
        (type_table[q].kind == type::Kind::dependent ||
         type_table[q].kind == type::Kind::class_type)) {
        qualified_type type = qualified_type::make(q, cv_none);
        uint32_t name = tokens.identifier(member.token());
        uint64_t value = dependent_value_alias |
                         dependent_value_code(dependent_value_form::member);
        if (negated)
            value |= dependent_value_negated;
        if (ns_depth > 1)
            value |= static_cast<uint64_t>(ns_depth) << 8;
        value |= static_cast<uint64_t>(alias) << 32;
        for (entity_index d : dependent_values_typed(value, name, type))
            if (entity_table[d].type == type && entity_table[d].name == name &&
                entity_table[d].value == value &&
                entity_table[d].enclosing == ns_scope)
                return d;
        entity_table[e].type = type;
        entity_table[e].name = name;
        entity_table[e].value = value;
        entity_table[e].enclosing = ns_scope;
        entity_table[e].first_member =
            static_cast<uint32_t>(dependent_value_arguments.size());
        entity_table[e].member_count =
            static_cast<uint32_t>(alias_arguments.size());
        for (size_t i = 0; i < alias_arguments.size(); i++) {
            dependent_value_arguments.append(alias_arguments[i]);
            dependent_value_template_names.append(alias_template_names[i]);
        }
        dependent_values.append(e);
        return e;
    }
    if (r == analysis_result::well_formed &&
        type_table[q].kind == type::Kind::class_type && !level)
        return static_member_value_entity(type_table[q].entity,
                                          tokens.identifier(member.token()), e,
                                          negated);
    if (r != analysis_result::well_formed ||
        type_table[q].kind != type::Kind::dependent ||
        entity_table[type_table[q].entity].kind !=
            entity::Kind::template_specialization)
        return e;
    qualified_type type = qualified_type::make(q, cv_none);
    uint32_t name = tokens.identifier(member.token());
    uint64_t value = dependent_value_code(dependent_value_form::member);
    if (negated)
        value |= dependent_value_negated;
    if (ns_depth > 1)
        value |= static_cast<uint64_t>(ns_depth) << 8;
    /* (the member class's name, plus one, in the upper half) */
    value |= static_cast<uint64_t>(level) << 32;
    /* [impl.clang] the unresolved name has the template arguments written,
       not the specialization's defaulted ones: their number, in
       member_count */
    uint32_t written_count = 0;
    for (uint32_t i = 2; i + 1 < spec_node.size(); i++) {
        if (spec_node[i].is(syntax_kind::template_argument_list)) {
            for (SyntaxElement x : spec_node[i].elements())
                if (!x.is(preprocessing_op_or_punc::COMMA))
                    written_count++;
        } else if (!spec_node[i].is(preprocessing_op_or_punc::COMMA)) {
            written_count++;
        }
    }
    for (entity_index d : dependent_values_typed(value, name, type))
        if (entity_table[d].type == type && entity_table[d].name == name &&
            entity_table[d].value == value &&
            entity_table[d].enclosing == ns_scope &&
            entity_table[d].member_count == written_count)
            return d;
    entity_table[e].member_count = written_count;
    entity_table[e].type = type;
    entity_table[e].name = name;
    entity_table[e].value = value;
    entity_table[e].enclosing = ns_scope;
    dependent_values.append(e);
    return e;
}

/* the written template arguments of template-id id, each a type-id
   (its own unsupported records left out); false if one is not */
bool semantic_analysis::written_type_arguments(
    SyntaxElement id, owned_array<qualified_type> &out,
    owned_array<entity_index> *template_names)
{
    owned_array<SyntaxElement> written;
    for (uint32_t i = 2; i + 1 < id.size(); i++) {
        if (id[i].is(syntax_kind::template_argument_list))
            for (SyntaxElement x : id[i].elements())
                written.append(x);
        else
            written.append(id[i]);
    }
    for (SyntaxElement a : written) {
        if (a.is(preprocessing_op_or_punc::COMMA))
            continue;
        if (!a.is(syntax_kind::type_id))
            return false;
        size_t unsupported_before = unsupported.size();
        qualified_type t;
        analysis_result r = type_id(a).into(t);
        unsupported.resize(unsupported_before);
        if (r != analysis_result::well_formed) {
            /* [temp.arg.template]/1: a class or alias template's name
               alone (LLVM's is_detected<HasByteSwapT, T>), not a template
               template-parameter */
            entity_index named{};
            if (template_names && a.size() == 1 && a[0].is_node() &&
                a[0].size() == 1 && a[0][0].is_identifier()) {
                lookup_result found = lookup_unqualified(
                    tokens.identifier(a[0][0].token()), lookup_filter::any);
                named = found.entity;
                if (!named)
                    named = found.unknown_entity;
            }
            if (!named || entity_table[named].argument_bound ||
                (!alias_template_of(named) && !class_template_of(named)))
                return false;
            out.append(qualified_type());
            template_names->append(named);
            continue;
        }
        out.append(t);
        if (template_names)
            template_names->append(entity_index{});
    }
    return true;
}

/* an operand of a value-dependent argument that is not dependent itself:
   C<args>::name of a class known once the enclosing class template's
   arguments are (fp<R>::value in a member of D<long>), a static data
   member, which [abi:mangle.template-arg] spells as an external name,
   L_Z <encoding> E (dependent_value_form::static_member, logical_not
   around it for [!]); e if it is not one */
entity_index semantic_analysis::static_member_value_entity(entity_index c,
                                                           uint32_t name,
                                                           entity_index e,
                                                           bool negated)
{
    size_t unsupported_before = unsupported.size();
    lookup_result x = lookup_qualified(c, name, lookup_filter::any);
    unsupported.resize(unsupported_before);
    if (!x.entity || entity_table[x.entity].kind != entity::Kind::variable ||
        entity_table[x.entity].nonstatic_member)
        return e;
    entity_index member = 0;
    for (entity_index d : dependent_values_like(
             dependent_value_code(dependent_value_form::static_member),
             x.entity.index()))
        if (entity_table[d].value ==
                dependent_value_code(dependent_value_form::static_member) &&
            entity_table[d].name == x.entity.index())
            member = d;
    if (!member) {
        member = e;
        entity_table[member].name = x.entity.index();
        entity_table[member].value =
            dependent_value_code(dependent_value_form::static_member);
        dependent_values.append(member);
    }
    if (!negated)
        return member;
    for (entity_index d : dependent_values_like(
             dependent_value_code(dependent_value_form::logical_not), 0))
        if (entity_table[d].value ==
                dependent_value_code(dependent_value_form::logical_not) &&
            entity_table[d].enclosing == member)
            return d;
    entity_index n = entity_table.make(entity::Kind::dependent_value, 0, 0);
    entity_table[n].enclosing = member;
    entity_table[n].value =
        dependent_value_code(dependent_value_form::logical_not);
    dependent_values.append(n);
    return n;
}

/* [temp.dep.constexpr]/2: the entity the identifier at t of the expression
   starting at first names, if naming it makes the expression
   value-dependent: a template parameter, or an entity whose type depends
   on one (0 if it does not) */
entity_index semantic_analysis::dependent_entity_named(token_index t,
                                                       token_index first)
{
    lookup_result x =
        lookup_unqualified(tokens.identifier(t), lookup_filter::any);
    entity_index e = x.entity;
    /* (a template's own non-type parameter is the entity an unfollowed
       lookup found) */
    if (!e)
        e = x.unknown_entity;
    if (!e)
        e = find_pack(tokens.identifier(t));
    if (!e)
        return 0;
    /* [temp.dep.constexpr]/2 with [expr.sizeof]/5: sizeof...(P) of a pack
       an instantiation bound is its number of elements, whatever they are:
       no dependence ([impl.clang] folded, sizeof...(_Args) != 0 in
       libc++'s _Or) */
    if (entity_table[e].kind == entity::Kind::pack && t >= first + 3 &&
        tokens[t - 1].kind == token_kind::operator_or_punctuator &&
        preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc) ==
            preprocessing_op_or_punc::LEFT_PARENTHESIS &&
        tokens[t - 2].kind == token_kind::operator_or_punctuator &&
        preprocessing_op_or_punc_primary(tokens[t - 2].op_or_punc) ==
            preprocessing_op_or_punc::ELLIPSIS &&
        this->syntax_parser.keyword_of(tokens[t - 3]) ==
            standard_keyword::sizeof_)
        return 0;
    const entity &named = entity_table[e];
    /* (or an alias template's parameter bound to such an argument) */
    if ((named.kind == entity::Kind::none && named.template_record &&
         !named.held_by_template) ||
        is_template_template_parameter(e) ||
        named.kind == entity::Kind::dependent_value ||
        bound_pack_is_dependent(e))
        return e;
    if (named.kind != entity::Kind::none &&
        depends_on_template_parameter(named.type))
        return e;
    return 0;
}

/* [temp.dep.constexpr]/2: a variable template's specialization v<args>
   with a dependent argument, as a value-dependent template-argument
   (enable_if_t<is_fp<T>, bool>): a dependent specialization of the
   variable template (one per arguments), which [abi:mangle.template-arg]
   spells X <source-name> <template-args> E (variable_specialization);
   e if it is not one */
entity_index semantic_analysis::dependent_variable_specialization(
    SyntaxRef id, entity_index e, bool negated, entity_index scope)
{
    if (id.size() < 3 || !id[0].is_identifier())
        return e;
    lookup_result x;
    if (scope)
        x = lookup_qualified(scope, tokens.identifier(id[0].token()),
                             lookup_filter::any);
    else
        x = lookup_unqualified(tokens.identifier(id[0].token()),
                               lookup_filter::any);
    entity_index named = x.entity;
    if (!named)
        named = x.unknown_entity;
    template_ref vt = variable_template_of(named);
    if (!vt)
        return e;
    size_t unsupported_before = unsupported.size();
    owned_array<template_argument> arguments;
    analysis_result r = template_id_arguments(id, vt, arguments);
    unsupported.resize(unsupported_before);
    if (r != analysis_result::well_formed)
        return e;
    bool dependent = false;
    for (const template_argument &a : arguments)
        if (a.kind == template_argument::kind_t::pack ||
            depends_on_template_parameter(a.type) || a.template_entity)
            dependent = true;
    if (!dependent)
        return e;
    entity_index v = function_templates[vt].entity;
    entity_index s = 0;
    const record_chains &chains = instantiations_of_templates();
    for (uint32_t n = chains.first(v); n; n = chains.after(n)) {
        const instantiation_record &i =
            instantiations[instantiation_ref::from_number(n)];
        if (i.argument_count != arguments.size() || !i.specialization ||
            entity_table[i.specialization].kind !=
                entity::Kind::template_specialization)
            continue;
        bool same = true;
        for (uint32_t k = 0; k < i.argument_count && same; k++)
            same = template_arguments[i.first_argument + k] == arguments[k];
        if (same)
            s = i.specialization;
    }
    if (!s) {
        instantiation_record record;
        record.template_entity = v;
        record.first_argument =
            static_cast<uint32_t>(template_arguments.size());
        record.argument_count = static_cast<uint32_t>(arguments.size());
        for (const template_argument &a : arguments)
            template_arguments.append(a);
        s = entity_table.make(entity::Kind::template_specialization,
                              entity_table[v].name, entity_table[v].enclosing);
        entity_table[s].type = qualified_type::make(
            type_table.of_entity(type::Kind::dependent, s), cv_none);
        entity_table[s].instantiation =
            instantiation_ref::at(instantiations.size());
        record.specialization = s;
        instantiations.append(record);
    }
    qualified_type type = entity_table[s].type;
    uint64_t value =
        dependent_value_code(dependent_value_form::variable_specialization);
    if (negated)
        value |= dependent_value_negated;
    for (entity_index d : dependent_values_like(value, 0))
        if (entity_table[d].type == type && entity_table[d].value == value &&
            entity_table[d].enclosing == scope)
            return d;
    entity_table[e].type = type;
    entity_table[e].value = value;
    entity_table[e].enclosing = scope;
    dependent_values.append(e);
    return e;
}

/* the scope around a template's own parameters: [temp.friend]/2, a friend
   template of a class is in the lexical scope of the class, whose names (a
   class template's arguments) its parameters see */
entity_index
semantic_analysis::template_lexical_outer(const function_template &ft) const
{
    if (ft.friend_class)
        return ft.friend_class;
    return entity_table[ft.entity].enclosing;
}

analysis_result semantic_analysis::substituted_parameter_type(
    template_ref template_index, uint32_t position,
    const template_argument *before, qualified_type &type,
    uint32_t pack_element)
{
    const function_template ft = function_templates[template_index];
    SyntaxRef node = template_parameter_nodes[ft.first_parameter + position];
    template_parameter_parts form;
    if (!template_parameter_form(node, form))
        return not_supported_because(
            node, "temp.param",
            "a non-type template parameter of an unhandled form");
    entity_index scope = argument_scope(ft.first_parameter, position, before,
                                        template_lexical_outer(ft));
    scoped_value in_scope(current_scope, scope);
    scoped_value horizon(lookup_horizon, ft.declaration.first_token());
    uint32_t pack_count = 0;
    bool expanded_pack =
        form.pack &&
        expansion_count(node[0].first_token(), node[0].end_token(), pack_count);
    if (expanded_pack && pack_element >= pack_count)
        return ill_formed(node,
                          "too many template arguments for expanded non-type "
                          "template parameter pack",
                          "temp.arg");
    analysis_result r = analysis_result::well_formed;
    qualified_type t;
    {
        expansion_scope exp(*this, expanded_pack, pack_element);
        specified sp;
        r = decl_specifier_seq(node[0], sp, false);
        t = sp.type;
        if (r == analysis_result::well_formed && form.has_declarator) {
            declarator_meaning dm;
            flag_set pack(pack_declarator, true);
            r = declarator(node, form.declarator, t, dm);
        }
    }
    if (r != analysis_result::well_formed)
        return r;
    type = qualified_type::make(t.unqualified(), cv_none);
    /* [temp.param]/8: "A non-type template-parameter of type 'array of T'
       or 'function type T' is adjusted to be of type 'pointer to T'." */
    const struct type &adjusted = type_table[type.unqualified()];
    if (adjusted.kind == type::Kind::array)
        type = qualified_type::make(type_table.pointer_to(adjusted.operand),
                                    cv_none);
    else if (adjusted.kind == type::Kind::function)
        type = qualified_type::make(type_table.pointer_to(type), cv_none);
    return analysis_result::well_formed;
}

/*
 * [temp.arg.type]/1: "A template-argument for a template-parameter which
 * is a type shall be a type-id."  [temp.arg.nontype]/2: "A template-argument
 * for a non-type template-parameter shall be a converted constant
 * expression of the type of the template-parameter" (integral here).
 */
analysis_result semantic_analysis::template_argument_for(
    SyntaxRef at, template_ref template_index, uint32_t position,
    SyntaxElement written, const template_argument *before,
    template_argument &out, uint32_t pack_element)
{
    const function_template ft = function_templates[template_index];
    entity_index p = template_parameter_entities[ft.first_parameter + position];
    out = template_argument();
    if (entity_table[p].kind == entity::Kind::template_entity)
        return template_template_argument(at, p, written, out);
    if (entity_table[p].kind == entity::Kind::typedef_name) {
        if (written.is(syntax_kind::qualified_id)) {
            type_index qt = 0;
            Qualifiers cv = cv_none;
            VTRY(qr, qualified_type_name(written, qt, cv));
            out.type = qualified_type::make(qt, cv);
            return analysis_result::well_formed;
        }
        /* [temp.arg]/2: "an ambiguity between a type-id and an expression
           is resolved to a type-id": a name the parser did not know for a
           type (a member class defined outside its class template naming
           another in its base-clause) */
        if (written.is_token() && written.is_identifier()) {
            lookup_result named = lookup_unqualified(
                tokens.identifier(written.token()), lookup_filter::any);
            entity_index t = named.entity;
            if (t && !named.ambiguous &&
                (entity_table[t].kind == entity::Kind::class_type ||
                 entity_table[t].kind == entity::Kind::enumeration ||
                 entity_table[t].kind == entity::Kind::typedef_name)) {
                used(written.token(), t);
                out.type = entity_table[t].type;
                if (entity_table[t].kind != entity::Kind::typedef_name)
                    out.type =
                        qualified_type::make(out.type.unqualified(), cv_none);
                return analysis_result::well_formed;
            }
        }
        /* [temp.arg.type]/1: "A template-argument for a template
           template-parameter..." is a type-id for a type parameter: a
           literal names no type */
        if (written.is_token() &&
            tokens[written.token()].kind == token_kind::literal)
            return ill_formed(at,
                              "a literal is not a type, the template argument "
                              "of a type parameter",
                              "temp.arg.type");
        if (!written.is(syntax_kind::type_id))
            return ill_formed(at,
                              "a type template argument that is not a type-id",
                              "temp.arg");
        placeholder_forbidden = "in a template argument";
        return type_id(written).into(out.type);
    }
    if (written.is(syntax_kind::type_id))
        return not_supported_because(
            at, "temp.arg",
            "a type-id as the argument of a non-type template parameter");
    qualified_type to = entity_table[p].type;
    /* ([dcl.type.auto.deduct]/4: auto* is a placeholder parameter too,
       its argument's whole type deduced and then checked below) */
    bool placeholder_to =
        (type_table[to.unqualified()].kind == type::Kind::placeholder ||
         (type_table[to.unqualified()].kind == type::Kind::pointer &&
          contains_placeholder(to))) &&
        !to.cv();
    /* [temp.param]/4: a parameter whose type is an earlier type parameter
       of the template (template <class T, T v>): that argument's type, the
       cv-qualifiers ignored (/6) */
    uint32_t typed_by = own_type_parameter_position(
        to, entity_table[p].enclosing, ft.first_parameter);
    if (typed_by != UINT32_MAX) {
        if (!before || typed_by >= position ||
            before[typed_by].kind != template_argument::kind_t::type)
            return not_supported_because(
                at, "temp.arg.nontype",
                "a parameter typed by a type parameter with no argument yet");
        to = qualified_type::make(before[typed_by].type.unqualified(), cv_none);
        /* (a type that is itself a template parameter, in a partial
           specialization's arguments: a name of the same type or a
           value-dependent expression below, else refused there) */
        if (class_parameter_before_cxx20(to))
            return ill_formed(at,
                              "a non-type template parameter of class type "
                              "before C++20",
                              "temp.param");
        if (!depends_on_template_parameter(to) &&
            !structural_parameter_type(to))
            return not_supported_because(
                at, "temp.arg.nontype",
                "a template parameter of a non-structural type argument");
    } else if (!placeholder_to && depends_on_template_parameter(to)) {
        /* another dependent type: the parameter's type with the arguments
           before it, which may fail to be one ([temp.deduct]/8) */
        if (position && !before)
            return not_supported_because(at, "temp.arg.nontype",
                                         "a dependent parameter type with no "
                                         "earlier arguments to substitute");
        VTRY(r, substituted_parameter_type(template_index, position, before, to,
                                           pack_element));
        /* still dependent (template <class C, typename C::type = 0> with C
           a template parameter): the argument is value-dependent
           ([temp.dep.constexpr]/2), checked against the parameter's type
           ([temp.arg.nontype]/2) once an instantiation gives C */
        if (depends_on_template_parameter(to)) {
            bool names_parameter = false;
            token_index first = written.token();
            token_index end = first + 1;
            if (!written.is_token()) {
                first = written.first_token();
                end = written.end_token();
            }
            if (end == first + 1 &&
                tokens[first].kind == token_kind::identifier) {
                lookup_result x = lookup_unqualified(tokens.identifier(first),
                                                     lookup_filter::any);
                entity_index named = x.entity;
                if (!named)
                    named = x.unknown_entity;
                names_parameter =
                    named && entity_table[named].kind == entity::Kind::none &&
                    entity_table[named].template_record;
                if (named && entity_table[named].kind == entity::Kind::none &&
                    entity_table[named].template_record &&
                    !entity_table[named].held_by_template &&
                    entity_table[named].type == to) {
                    out.kind = template_argument::kind_t::value;
                    out.type = to;
                    out.template_entity = named;
                    out.value = entity_table[named].value;
                    return analysis_result::well_formed;
                }
            }
            /* [temp.class.spec]/8.2: "The type of a template parameter
               corresponding to a specialized non-type argument shall not be
               dependent on a parameter of the specialization" (A<X, &array>
               of int (*)[X]) */
            if (specialized_arguments && !names_parameter)
                return ill_formed(at,
                                  "the type of the template parameter of a "
                                  "specialized non-type argument depends on a "
                                  "parameter of the specialization",
                                  "temp.class.spec");
            out.kind = template_argument::kind_t::value;
            out.type = to;
            out.template_entity = dependent_value_entity(written);
            out.value = UINT32_MAX;
            return analysis_result::well_formed;
        }
        if (class_parameter_before_cxx20(to))
            return ill_formed(at,
                              "a non-type template parameter of class type "
                              "before C++20",
                              "temp.param");
        if (!structural_parameter_type(to))
            return not_supported_because(
                at, "temp.arg.nontype",
                "a substituted parameter type that is not structural");
    }
    /* [temp.param]/6, [temp.deduct]/11: before C++20 no non-type
       template-parameter has a class type, substituted either
       (template <class T, T v> with T a class) */
    if (type_table[to.unqualified()].kind == type::Kind::class_type &&
        tokens.files.behavior.edition < standard_edition::cplusplus_20)
        return ill_formed(at,
                          "a non-type template-parameter of class type "
                          "requires C++20",
                          "temp.param");
    /* in a template's own declaration, a non-type template-parameter's
       name: a value dependent argument ([temp.dep.constexpr]/2), of a
       parameter of the same type */
    token_index first = written.token();
    token_index end = first + 1;
    if (!written.is_token()) {
        first = written.first_token();
        end = written.end_token();
    }
    if (end == first + 1 && tokens[first].kind == token_kind::identifier) {
        lookup_result x =
            lookup_unqualified(tokens.identifier(first), lookup_filter::any);
        entity_index named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (named && entity_table[named].kind == entity::Kind::none &&
            entity_table[named].template_record &&
            !entity_table[named].held_by_template) {
            if (placeholder_to)
                to = qualified_type::make(
                    entity_table[named].type.unqualified(), cv_none);
            /* [dcl.type.auto.deduct]/2: the name of a parameter declared
               with a placeholder (template <auto V>) has a type only once
               V's argument is known, so the argument is value-dependent
               and is checked against this parameter's type
               ([temp.arg.nontype]/2) at the instantiation (a scalar
               integral or enumeration type only: a reference or pointer
               parameter's argument needs the deduced type now,
               [temp.deduct.type]/ex 13) */
            bool deferred =
                type_table[entity_table[named].type.unqualified()].kind ==
                    type::Kind::placeholder &&
                (is_integral(to) ||
                 type_table[to.unqualified()].kind == type::Kind::enumeration);
            /* [temp.arg.nontype]/2, [expr.const]/10: an integral
               conversion of a value-dependent name (an int parameter as a
               std::size_t one's argument) is made and checked for
               narrowing with the instantiation's value */
            qualified_type from = entity_table[named].type;
            /* [conv.prom]/4: an unscoped enumeration's value promotes to an
               integral type, as a converted constant expression may
               ([expr.const]/10): such a parameter (TagT N with TagT an
               enumeration, LLVM's PointerSumType) is as an integral one */
            bool integral_from = is_integral(from);
            if (unscoped_enumeration(from) && is_integral(to) &&
                fundamental_of(to) != fundamental_type::bool_)
                integral_from = true;
            /* (not in a function parameter's type or a specialization's
               arguments, which deduction matches against: [temp.deduct.type]
               /17's types shall not differ there, which it does not
               check) */
            deferred = deferred ||
                       (integral_from && is_integral(to) &&
                        fundamental_of(to) != fundamental_type::bool_ &&
                        !parameter_specifiers && !declaring_specializations);
            /* (a class parameter's argument is converted from another
               type, checked below: value-dependent) */
            bool converted =
                type_table[to.unqualified()].kind == type::Kind::class_type &&
                !(entity_table[named].type == to);
            /* [temp.deduct.type]/17: in a type deduction matches, a
               parameter whose type differs from the one of the template
               named is the argument as it is (the types are compared by
               the deduction, which fails then); cv-qualifiers of the
               parameter's type are ignored ([temp.param]/6) */
            bool matched_elsewhere =
                is_integral(to) && (type_table[from.unqualified()].kind ==
                                        type::Kind::template_parameter ||
                                    (parameter_specifiers && integral_from));
            if (matched_elsewhere)
                deferred = true;
            if (!deferred && !converted && !(entity_table[named].type == to))
                return not_supported_because(
                    at, "temp.arg.nontype",
                    "a non-type parameter used as an argument of another type");
            if (!converted) {
                out.kind = template_argument::kind_t::value;
                out.type = to;
                /* (what the deduction compares with the argument's type) */
                /* (an unscoped enumeration's: the integral parameter's
                   type it promotes to) */
                if (matched_elsewhere &&
                    (is_integral(from) || type_table[from.unqualified()].kind ==
                                              type::Kind::template_parameter))
                    out.type = entity_table[named].type;
                out.template_entity = named;
                out.value = entity_table[named].value;
                return analysis_result::well_formed;
            }
        }
        /* an alias template's parameter bound to a value-dependent
           argument (enable_if_t<is_integral<T>::value, int>): that
           argument */
        if (named &&
            entity_table[named].kind == entity::Kind::dependent_value) {
            out.kind = template_argument::kind_t::value;
            out.type = to;
            out.template_entity = named;
            out.value = UINT32_MAX;
            return analysis_result::well_formed;
        }
        /* in an instantiation, a pointer, reference or std::nullptr_t
           parameter's name (bind_template_argument): its argument */
        if (named && entity_table[named].kind == entity::Kind::none &&
            !entity_table[named].instantiation &&
            !entity_table[named].template_record &&
            entity_table[named].defined &&
            (placeholder_to || entity_table[named].type == to)) {
            if (placeholder_to)
                to = qualified_type::make(
                    entity_table[named].type.unqualified(), cv_none);
            out.kind = template_argument::kind_t::value;
            out.type = to;
            out.value = entity_table[named].value;
            return analysis_result::well_formed;
        }
    }
    if (placeholder_to) {
        /* [temp.dep.constexpr]/2: an expression naming a template parameter
           (cw<T::value>) is value-dependent, and so is its type
           ([temp.dep.expr]); the deduction of the placeholder
           ([temp.arg.nontype]/1) waits for the instantiation */
        /* (only an expression of qualified names and operators, T::value:
           a call or a pack expansion has rules of its own, and a bare
           parameter's name an operator's operand is refused as before) */
        bool qualified = false, other = false;
        for (token_index t = first; t < end; t++) {
            if (is_operator(tokens[t], preprocessing_op_or_punc::COLON_COLON))
                qualified = true;
            if (is_operator(tokens[t], preprocessing_op_or_punc::ELLIPSIS) ||
                (t + 1 < end && tokens[t].kind == token_kind::identifier &&
                 is_operator(tokens[t + 1],
                             preprocessing_op_or_punc::LEFT_PARENTHESIS)))
                other = true;
        }
        for (token_index t = first; qualified && !other && t < end; t++) {
            if (tokens[t].kind != token_kind::identifier ||
                !dependent_entity_named(t, first))
                continue;
            out.kind = template_argument::kind_t::value;
            out.type = to;
            out.template_entity = dependent_value_entity(written);
            out.value = UINT32_MAX;
            return analysis_result::well_formed;
        }
    }
    if (placeholder_to) {
        /* [temp.arg.nontype]/1: deduce the placeholder parameter type
           from the template argument expression */
        expression_meaning m;
        VTRY(r, expression(written, m));
        qualified_type deduced = m.type;
        bool decltype_auto = false;
        contains_placeholder(entity_table[p].type, decltype_auto);
        const struct type &mr = type_table[deduced.unqualified()];
        if (decltype_auto) {
            /* [dcl.type.auto.deduct]/5: for decltype(auto) the type is
               decltype(E): a parenthesized lvalue gives T&
               (template<decltype(auto) v> of (y)), a reference variable
               its declared type */
            if (!decltype_of(m, names_entity(written), deduced))
                return not_supported_because(
                    at, "dcl.type.auto.deduct",
                    "an argument whose decltype(auto) type cannot be "
                    "determined");
            /* [temp.param]/6: "The top-level cv-qualifiers on the
               template-parameter are ignored when determining its type"
               (decltype(n) of const int n is int here) */
            deduced = qualified_type::make(deduced.unqualified(), cv_none);
        } else if (mr.kind == type::Kind::function ||
                   mr.kind == type::Kind::array)
            deduced = decayed(deduced);
        else
            deduced = qualified_type::make(deduced.unqualified(), cv_none);
        /* [dcl.type.auto.deduct]/5: decltype(auto)'s type is the
           argument's decltype ([dcl.type.decltype]/1): a reference for a
           parenthesized lvalue or an xvalue ((y) deduces Y&) */
        bool by_decltype = false;
        entity_index decltype_constraint = {};
        contains_placeholder(entity_table[p].type, by_decltype,
                             decltype_constraint);
        qualified_type declared_type;
        if (by_decltype &&
            decltype_of(m, names_entity(written), declared_type)) {
            type::Kind dk = type_table[declared_type.unqualified()].kind;
            if (dk == type::Kind::lvalue_reference ||
                dk == type::Kind::rvalue_reference)
                deduced = declared_type;
        }
        /* [temp.param]/6: a non-type parameter is not of type void */
        if (type_table[deduced.unqualified()].kind == type::Kind::fundamental &&
            type_table[deduced.unqualified()].fundamental ==
                fundamental_type::void_)
            return ill_formed(at,
                              "a template parameter deduced to the type void",
                              "temp.param");
        /* [temp.arg.nontype]/1, [dcl.type.class.deduct]/1: a parameter
           of a deduced class type (template <StringLiteral N>) takes the
           class class template argument deduction gives for the argument
           as an initializer (V8's ComponentWithZone<kGraphZoneName>) */
        if (entity_index named_template =
                placeholder_class_template(entity_table[p].type)) {
            entity_index deduced_c{};
            template_ref deducing =
                class_template_for_deduction(named_template);
            if (!deducing || function_templates[deducing].is_alias)
                return not_supported_because(
                    at, "dcl.type.class.deduct",
                    "class template argument deduction for a template "
                    "argument through an alias template");
            VTRY(ctad, deduced_class(at, deducing, deduced_c, written));
            if (!deduced_c)
                return not_supported_because(
                    at, "dcl.type.class.deduct",
                    "class template argument deduction for a template "
                    "argument that deduces no class");
            deduced = entity_table[deduced_c].type;
        }
        if (!structural_parameter_type(deduced))
            return not_supported_because(
                at, "temp.arg.nontype",
                "a placeholder parameter deduced to a non-structural type");
        /* [temp.param]/4, [dcl.type.auto.deduct]/6: a type-constraint's
           immediately-declared constraint for the deduced type shall be
           satisfied */
        entity_index constrained_by = 0;
        contains_placeholder(entity_table[p].type, none_value, constrained_by);
        if (constrained_by && !depends_on_template_parameter(deduced)) {
            VTRY(constraint_result,
                 placeholder_constraint(at, constrained_by, deduced));
        }
        if (entity_index named =
                placeholder_class_template(entity_table[p].type)) {
            if (!specializes_placeholder_template(named, deduced))
                return not_supported_because(
                    at, "dcl.type.class.deduct",
                    "class template argument deduction for a template "
                    "argument");
        }
        to = deduced;
    }
    /* [impl.clang] an expression of an alias template's specialization
       of dependent arguments that names the alias's parameters
       (alias_argument_kept): kept, as a value-dependent one is */
    if ((is_integral(to) ||
         type_table[to.unqualified()].kind == type::Kind::enumeration) &&
        alias_argument_kept(written)) {
        out.kind = template_argument::kind_t::value;
        out.type = to;
        out.template_entity = dependent_value_entity(written);
        out.value = UINT32_MAX;
        return analysis_result::well_formed;
    }
    /* [temp.dep.constexpr]/2: another expression naming a template
       parameter (is_integral<T>::value): value-dependent, not analysed
       until an instantiation gives the parameters values */
    for (token_index t = first; t < end; t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        if (!dependent_entity_named(t, first))
            continue;
        /* (a parameter's type that depends on another parameter,
           SameType<void (U::*)(unsigned), &U::setHash>: the argument is
           checked against it once an instantiation gives both,
           [temp.arg.nontype]/2) */
        if (!is_integral(to) &&
            type_table[to.unqualified()].kind != type::Kind::enumeration &&
            type_table[to.unqualified()].kind != type::Kind::class_type &&
            !depends_on_template_parameter(to))
            return not_supported_because(
                at, "temp.dep.constexpr",
                "a dependent argument for a non-integral, non-enumeration "
                "parameter");
        out.kind = template_argument::kind_t::value;
        out.type = to;
        out.template_entity = dependent_value_entity(written);
        out.value = UINT32_MAX;
        return analysis_result::well_formed;
    }
    /* [temp.class.spec]/8.2: the parameter's type shall not depend on a
       parameter of the specialization (A<X, &array> of int (*)[X]) */
    if (specialized_arguments && depends_on_template_parameter(to))
        return ill_formed(at,
                          "the type of the template parameter of a specialized "
                          "non-type argument depends on a parameter of the "
                          "specialization",
                          "temp.class.spec");
    if (address_parameter_type(to))
        return address_argument(at, to, written, out);
    if (type_table[to.unqualified()].kind == type::Kind::class_type)
        return class_argument(at, to, written, out);
    if (type_table[to.unqualified()].kind == type::Kind::pointer_to_member)
        return member_pointer_argument(at, to, written, out);
    const struct type &tr = type_table[to.unqualified()];
    if (tr.kind == type::Kind::fundamental &&
        tr.fundamental == fundamental_type::std_nullptr_t) {
        /* [temp.arg.nontype]/2: a converted constant expression of the
           type; every one has the null pointer value ([basic.fundamental]).
           A null pointer constant of another type is not followed */
        if (!written.is_token() ||
            this->syntax_parser.keyword_of(tokens[written.token()]) !=
                standard_keyword::nullptr_) {
            expression_meaning null;
            VTRY(er, expression(written, null));
            VTRY_SET(er, operand_value(at, null));
            if (fundamental_of(null.type) != fundamental_type::std_nullptr_t)
                return not_supported_because(
                    at, "temp.arg.nontype",
                    "a std::nullptr_t argument of another type");
            bool constant = false;
            VTRY_SET(er, constant_expression(at, null, constant));
            if (!constant)
                return not_supported_because(
                    at, "temp.arg.nontype",
                    "a std::nullptr_t argument that is not a constant "
                    "expression");
        }
        out.kind = template_argument::kind_t::value;
        out.type = to;
        return analysis_result::well_formed;
    }
    /* the kind read before the expression's analysis, which may add types
       (and move the table tr is in) */
    type::Kind to_kind = tr.kind;
    expression_meaning m;
    analysis_result r = expression(written, m);
    /* [temp.arg.nontype]/2, [expr.const]/10: a converted constant
       expression, whose conversion sequence may be user-defined: a
       conversion function to the parameter's type (V8's
       MaybeRepVector<MaybeRegisterRepresentation::Word32()> of an Enum
       parameter, through constexpr operator Enum()) */
    if (r == analysis_result::well_formed &&
        type_table[m.type.unqualified()].kind == type::Kind::class_type &&
        (to_kind == type::Kind::enumeration || is_integral(to))) {
        VTRY(conversion,
             conversion_function_call(
                 at, m, qualified_type::make(to.unqualified(), cv_none), false)
                 .result());
    }
    if (r == analysis_result::well_formed)
        VTRY_SET(r, operand_value(at, m));
    if (to_kind == type::Kind::enumeration) {
        /* [expr.const]/10's converted constant expression of an
           enumeration type: one of that type (no conversion) */
        type::Kind from_kind = type_table[m.type.unqualified()].kind;
        /* no standard conversion gives an enumeration from an integer or
           from another enumeration ([conv.integral]/1): no converted
           constant expression, a substitution failure in deduction */
        if (r == analysis_result::well_formed &&
            m.type.unqualified() != to.unqualified() &&
            (from_kind == type::Kind::fundamental ||
             from_kind == type::Kind::enumeration))
            return ill_formed(at,
                              "an enumeration parameter's argument of another "
                              "type is no converted constant expression",
                              "temp.arg.nontype");
        if (m.type.unqualified() != to.unqualified())
            return not_supported_because(
                at, "temp.arg.nontype",
                "an enumeration parameter's argument of another type");
        bool constant = false;
        VTRY_SET(r, constant_expression(at, m, constant));
        if (!constant)
            return not_supported_because(
                at, "temp.arg.nontype",
                "an enumeration argument that is not a constant expression");
        out.kind = template_argument::kind_t::value;
        out.type = to;
        out.value = m.value;
        return analysis_result::well_formed;
    }
    /* [temp.class.spec]/8.2: "The type of a template parameter
       corresponding to a specialized non-type argument shall not be
       dependent on a parameter of the specialization" (C<T, 1> of
       template<class T, T t> struct C) */
    if (specialized_arguments &&
        type_table[to.unqualified()].kind == type::Kind::template_parameter)
        return ill_formed(at,
                          "the type of the template parameter of a specialized "
                          "non-type argument depends on a parameter of the "
                          "specialization",
                          "temp.class.spec");
    if (!is_integral(to)) {
        const char *what = "parameter is of a type that is not integral";
        switch (type_table[to.unqualified()].kind) {
        case type::Kind::pointer_to_member:
            what = "parameter is a pointer to member";
            break;
        case type::Kind::lvalue_reference:
        case type::Kind::rvalue_reference:
            what = "parameter is a reference";
            break;
        case type::Kind::pointer:
            what = "parameter is a pointer";
            break;
        case type::Kind::fundamental:
            what = "parameter is of floating-point type";
            break;
        default:
            break;
        }
        return not_supported_because(at, "temp.arg.nontype", what);
    }
    /* [expr.const]/10, [conv.prom]/3-4: a converted constant expression
       allows the integral promotions: an unscoped enumerator is its value
       as the promoted underlying type (fmt's conditional_t<long_short,
       ...>, long_short an enumerator) */
    if (auto enumeration = enumeration_of(m.type)) {
        const EnumProperties &en = enumeration->properties();
        if (!en.scoped && en.promoted != fundamental_type::none)
            m.type = qualified_type::make(type_table.fundamental(en.promoted),
                                          cv_none);
    }
    /* [expr.const]/10: a converted constant expression of integral type
       allows no conversion from a scoped enumeration ([conv.integral]/1
       converts only an unscoped one): LLVM's read<uint16_t, E> against
       read<value_type, size_t alignment> is a substitution failure */
    if (scoped_enumeration(m.type))
        return ill_formed(at,
                          "a scoped enumeration value is no converted "
                          "constant expression of an integral type",
                          "temp.arg.nontype");
    if (!is_integral(m.type)) {
        const char *what = "argument is of a type that is not integral";
        switch (type_table[m.type.unqualified()].kind) {
        case type::Kind::class_type:
            what = "argument is of class type";
            break;
        case type::Kind::pointer:
            what = "argument is a pointer";
            break;
        case type::Kind::fundamental:
            what = "argument is of floating-point type";
            break;
        case type::Kind::dependent:
            what = "argument is of a dependent type";
            break;
        case type::Kind::enumeration:
            what = "argument is of enumeration type";
            break;
        default:
            break;
        }
        return not_supported_because(at, "temp.arg.nontype", what);
    }
    bool constant = false;
    r = integral_constant_expression(at, m, constant);
    if (r == analysis_result::well_formed && constant)
        VTRY_SET(r, converted_constant_expression(at, m, fundamental_of(to),
                                                  constant));
    if (!constant)
        return not_supported_because(at, "temp.arg.nontype",
                                     "argument is not constant");
    out.kind = template_argument::kind_t::value;
    out.type = to;
    out.value = m.value;
    return analysis_result::well_formed;
}

/*
 * [temp.arg.nontype]/2: a converted constant expression of a pointer or
 * reference type, whose value /3 restricts: "For a non-type
 * template-parameter of reference or pointer type ... the reference or
 * pointer value shall not refer to or be the address of (respectively): a
 * temporary object, a string literal object, the result of a typeid
 * expression, a predefined __func__ variable, or a subobject of one of the
 * above."  Here &id or id naming a variable of namespace scope (a function,
 * an array decaying to the pointer) of a type reference-compatible with the
 * one referred to, or nullptr: the argument's value is the entity (0 for a null pointer).
 */
analysis_result semantic_analysis::address_argument(SyntaxRef at,
                                                    qualified_type to,
                                                    SyntaxElement written,
                                                    template_argument &out)
{
    const struct type r = type_table[to.unqualified()];
    bool reference = r.kind == type::Kind::lvalue_reference;
    out.kind = template_argument::kind_t::value;
    out.type = to;
    if (!reference && written.is_token() &&
        written.keyword() == standard_keyword::nullptr_)
        return analysis_result::well_formed;
    SyntaxElement operand = written;
    bool address_of = false;
    if (written.is(syntax_kind::unary_expression) && written.size() == 2 &&
        written[0].is(preprocessing_op_or_punc::AMPERSAND)) {
        operand = written[1];
        address_of = true;
    }
    if (reference && address_of)
        return ill_formed(
            at, "the address-of operator for a reference parameter's argument",
            "temp.arg.nontype");
    /* [over.over]/1: "a non-type template parameter": an overload set's
       name is the function the parameter's type selects */
    function_set set;
    bool selected = named_function_set(operand, set);
    expression_meaning m;
    analysis_result result;
    if (selected)
        result = target_expression(operand, to, m);
    else
        result = expression(operand, m);
    if (result != analysis_result::well_formed)
        return result;
    entity_index e = m.entity;
    if (!e && !reference && written.is(syntax_kind::cast_expression)) {
        /* [conv.ptr]/1, [expr.static.cast]: (T)nullptr of the parameter's
           type is its null pointer value */
        SyntaxElement last = written[written.size() - 1];
        if (last.is_token() && last.keyword() == standard_keyword::nullptr_ &&
            m.type.unqualified() == to.unqualified())
            return analysis_result::well_formed;
    }
    if (!e) {
        /* [temp.arg.nontype]/2: the pointer or reference value shall not
           be or refer to "a string literal object" or a subobject of one
           ("Knope" + 1), nor "a temporary object" (a reference
           parameter's prvalue argument) */
        token_index first = operand.token();
        if (!operand.is_token())
            first = operand.first_token();
        if (tokens[first].literal == literal_kind::string_literal)
            return ill_formed(at,
                              "a string literal object, or a subobject of "
                              "one, as the argument of a pointer or "
                              "reference parameter",
                              "temp.arg.nontype");
        if (reference && m.category == value_category::prvalue)
            return ill_formed(at,
                              "a temporary object as the argument of a "
                              "reference parameter",
                              "temp.arg.nontype");
        /* [conv.ptr]/1: an integer or floating value that names nothing
           has no conversion to a pointer in a converted constant
           expression ([expr.const]/10): a null pointer is written as the
           literal or a cast of the parameter's type */
        const struct type &given = type_table[m.type.unqualified()];
        bool arithmetic = given.kind == type::Kind::enumeration;
        if (given.kind == type::Kind::fundamental)
            arithmetic = given.fundamental != fundamental_type::std_nullptr_t &&
                         given.fundamental != fundamental_type::void_;
        if (r.kind == type::Kind::pointer && arithmetic &&
            m.category == value_category::prvalue &&
            !contains_placeholder(to) && !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type))
            return ill_formed(at,
                              "an arithmetic value as the argument of a "
                              "pointer parameter",
                              "temp.arg.nontype");
        return not_supported_because(
            at, "temp.arg.nontype",
            "an address argument that does not name an entity");
    }
    const entity x = entity_table[e];
    /* [temp.spec]/6 checks the base-clause of a specialization, which is
       analysed only once the specialization is instantiated: one whose
       head selects from an overload set is not accepted unchecked */
    if (selected && x.details().next_overload && explicit_declaration_names)
        return not_supported_because(
            at, "temp.spec",
            "an overloaded function's address as a specialization's argument");
    /* /3: "... the result of a typeid expression" */
    if (x.details().typeinfo_of)
        return ill_formed(at,
                          "the reference or pointer value shall not refer to "
                          "or be the address of the result of a typeid "
                          "expression",
                          "temp.arg.nontype");
    /* (a static member of a class is such an object or function too:
       [class.static]; a non-static one has no address without an object) */
    bool static_member = false;
    if (x.enclosing &&
        entity_table[x.enclosing].kind == entity::Kind::class_type)
        static_member = !x.nonstatic_member;
    /* [temp.arg.nontype]/2 (C++17): an object of static storage duration
       declared in a block (V8's static constexpr char replacement[] in a
       function, the argument of CopyEscapedRaw<replacement>) */
    bool local_static =
        x.kind == entity::Kind::variable && !x.automatic &&
        !x.cxx_thread_local && x.enclosing && !is_namespace(x.enclosing) &&
        entity_table[x.enclosing].kind != entity::Kind::class_type;
    /* [impl.clang] (of a function that is no specialization and not
       inline, whose local the argument's specialization keeps to this
       translation unit, as clang does; a specialization's or an inline
       function's local
       needs the function emitted with it: not analysed) */
    if (local_static) {
        entity_index owner = enclosing_function(entity_table, e);
        local_static =
            owner && !entity_table[owner].instantiation &&
            (!entity_table[owner].inline_ ||
             entity_table[owner].linkage_of_name == entity::Linkage::internal);
    }
    /* [temp.inst]/4: the address names the member function of a class
       template specialization whose definition is not instantiated yet:
       the argument odr-uses it ([basic.def.odr]/5), so it is instantiated
       with the translation unit's other needed members */
    if (static_member && x.kind == entity::Kind::function && !unevaluated)
        mark_needed(e);
    if ((x.kind != entity::Kind::variable &&
         x.kind != entity::Kind::function) ||
        (x.instantiation && x.kind != entity::Kind::function) ||
        (x.details().next_overload && !selected) ||
        (!is_namespace(x.enclosing) && !static_member && !local_static) ||
        x.c11_thread_local)
        /* (an object of thread storage duration has no address that is
           the same in each thread: [temp.arg.nontype]/2's constant
           expression is clang's error) */
        return not_supported_because(at, "temp.arg.nontype",
                                     "an address argument not a plain "
                                     "namespace-scope or static member "
                                     "object or function");
    /* [expr.const]/10: a converted constant expression allows
       qualification and function pointer conversions, and a reference
       binding directly: the type referred to is reference-compatible
       ([dcl.init.ref]/4) with the object's, an array's element's for a
       pointer it decays to */
    /* clang's "builtin functions must be directly called" [impl.clang] */
    if (x.kind == entity::Kind::function && operand.is_token() &&
        operand.is_identifier() &&
        builtin_spelled(tokens.identifier(operand.token())))
        return not_supported_because(at, "temp.arg.nontype",
                                     "the address of a builtin function");
    /* (before C++11 only the parameter's own type: clang's later rules
       for an object of internal linkage are not checked) */
    bool converting =
        tokens.files.behavior.edition >= standard_edition::cplusplus_11;
    const struct type xr = type_table[x.type.unqualified()];
    auto fits = [&](qualified_type wanted, qualified_type given) {
        if (wanted == given)
            return true;
        return converting && reference_compatible(wanted, given);
    };
    bool same = false;
    if (reference || address_of)
        same = xr.kind != type::Kind::lvalue_reference &&
               xr.kind != type::Kind::rvalue_reference &&
               fits(r.operand, x.type);
    else if (xr.kind == type::Kind::array)
        same = fits(r.operand, xr.operand);
    else if (xr.kind == type::Kind::function)
        same = fits(r.operand, x.type);
    if (!same) {
        /* [expr.const]/10: no other conversion is left for an object or
           function of a known type: the referred-to type, the operand of &,
           an array's element or a function is not the one wanted, or an
           arithmetic object stands where a pointer is wanted ([temp.arg.
           nontype]/2).  A reference or a pointer named for its value, and
           a class with its conversion functions, are not judged */
        bool no_conversion = false;
        if (reference || address_of)
            no_conversion = xr.kind != type::Kind::lvalue_reference &&
                            xr.kind != type::Kind::rvalue_reference;
        else if (xr.kind == type::Kind::array ||
                 xr.kind == type::Kind::function)
            no_conversion = true;
        else if (xr.kind == type::Kind::enumeration)
            no_conversion = true;
        else if (xr.kind == type::Kind::fundamental)
            no_conversion = xr.fundamental != fundamental_type::std_nullptr_t;
        bool placeholder = false;
        contains_placeholder(to, placeholder);
        if (converting && no_conversion && !selected && !placeholder &&
            (reference || r.kind == type::Kind::pointer) &&
            !contains_placeholder(to) && !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(x.type) &&
            !depends_on_template_parameter(m.type))
            return ill_formed(at,
                              "the argument's type does not convert to the "
                              "parameter's type",
                              "temp.arg.nontype");
        return not_supported_because(
            at, "temp.arg.nontype",
            "an address argument whose type does not match the parameter");
    }
    out.value = e.index();
    return analysis_result::well_formed;
}

/*
 * [temp.arg.nontype]/2: a pointer to member parameter's argument, a
 * converted constant expression of the parameter's type ([expr.const]/10):
 * nullptr, or &C::m of exactly that type naming one non-static data member
 * or one function.  The value is the member's entity (0 for a null
 * member pointer); its uses have no rules yet, as an address's.
 */
analysis_result
semantic_analysis::member_pointer_argument(SyntaxRef at, qualified_type to,
                                           SyntaxElement written,
                                           template_argument &out)
{
    out.kind = template_argument::kind_t::value;
    out.type = to;
    if (written.is_token() && written.keyword() == standard_keyword::nullptr_)
        return analysis_result::well_formed;
    expression_meaning m;
    VTRY(r, target_expression(written, to, m));
    /* [expr.const]/10: the name of a constexpr variable that was
       initialized with &C::m has that value: its initializer's node */
    uint32_t value_node = m.node;
    bool written_address = written.is(syntax_kind::unary_expression) &&
                           written.size() == 2 &&
                           written[0].is(preprocessing_op_or_punc::AMPERSAND);
    if (!written_address && m.entity &&
        entity_table[m.entity].kind == entity::Kind::variable &&
        entity_table[m.entity].constexpr_ &&
        entity_table[m.entity].definition) {
        value_node = entity_table[m.entity].definition;
        while (value_node &&
               semantics[value_node].kind == semantic_node::Kind::conversion)
            value_node = semantics[value_node].a;
        written_address = value_node && semantics[value_node].kind ==
                                            semantic_node::Kind::member_pointer;
    }
    if (!written_address)
        return not_supported_because(at, "temp.arg.nontype",
                                     "pointer to member argument is not &C::m "
                                     "or nullptr");
    if (!(m.type.unqualified() == to.unqualified())) {
        if (substituting && !contains_placeholder(to) &&
            !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type))
            return ill_formed(at,
                              "the argument's type does not convert to the "
                              "parameter's type",
                              "temp.arg.nontype");
        return not_supported_because(at, "temp.arg.nontype",
                                     "pointer to member argument is of "
                                     "another type than the parameter");
    }
    entity_index e = 0;
    if (value_node &&
        semantics[value_node].kind == semantic_node::Kind::member_pointer)
        e = semantics[value_node].entity_a();
    if (!e ||
        (entity_table[e].kind != entity::Kind::variable &&
         entity_table[e].kind != entity::Kind::function) ||
        (entity_table[e].instantiation &&
         entity_table[e].kind != entity::Kind::function) ||
        entity_table[e].immediate ||
        (entity_table[e].kind == entity::Kind::function &&
         entity_table[e].constexpr_))
        /* (a consteval member function is not recorded: a constexpr one is
           left out; a consteval function's address is no constant expression,
           [expr.const]/13) */
        return not_supported_because(at, "temp.arg.nontype",
                                     "pointer to member argument names no "
                                     "one member that has an address");
    out.value = e.index();
    return analysis_result::well_formed;
}

/*
 * [temp.arg.template]/3: the argument's template-parameter-list matches
 * the parameter's when each parameter of the one has the same form
 * (kind, and a non-type parameter's type) as the other's; a pack of the
 * parameter's list matches zero or more of the argument's parameters of
 * its form; a pack of the argument's accepts any number of the
 * parameter's; and one the parameter's list leaves over has a default
 * template-argument or is a pack (P0522R0, [impl.clang] as clang's default).  A
 * template template-parameter among them matches only when its own list
 * is the same (anything else is unsupported, by the caller).
 */
bool semantic_analysis::template_parameters_match(
    const function_template &wanted, const function_template &given)
{
    if (given.parameter_count == wanted.parameter_count &&
        same_template_parameters(given.first_parameter, wanted.first_parameter,
                                 wanted.parameter_count))
        return true;
    auto same_form = [&](uint32_t i, uint32_t j) {
        const entity &x =
            entity_table[template_parameter_entities[wanted.first_parameter +
                                                     i]];
        const entity &y =
            entity_table[template_parameter_entities[given.first_parameter +
                                                     j]];
        if (x.kind != y.kind)
            return false;
        if (x.kind == entity::Kind::none) {
            /* [temp.arg.template]/3: R's parameter is at least as
               specialized as A's: a plain auto (template<auto n>) accepts
               any type of R's */
            bool plain_auto = false;
            if (type_table[y.type.unqualified()].kind ==
                type::Kind::placeholder) {
                bool decltype_auto = false;
                entity_index constrained = {};
                contains_placeholder(y.type, decltype_auto, constrained);
                plain_auto = !decltype_auto && !constrained;
            }
            return x.type == y.type || plain_auto;
        }
        if (x.kind == entity::Kind::template_entity) {
            const function_template p = function_templates[x.template_record];
            const function_template q = function_templates[y.template_record];
            return p.parameter_count == q.parameter_count &&
                   same_template_parameters(
                       p.first_parameter, q.first_parameter, p.parameter_count);
        }
        return true;
    };
    uint32_t j = 0;
    for (uint32_t i = 0; i < wanted.parameter_count; i++) {
        if (template_parameter_is_pack(wanted.first_parameter + i)) {
            while (j < given.parameter_count && same_form(i, j))
                j++;
            continue;
        }
        if (j >= given.parameter_count || !same_form(i, j))
            return false;
        if (!template_parameter_is_pack(given.first_parameter + j))
            j++;
    }
    for (; j < given.parameter_count; j++) {
        if (template_parameter_is_pack(given.first_parameter + j))
            continue;
        template_parameter_parts form;
        if (!template_parameter_form(
                template_parameter_nodes[given.first_parameter + j], form) ||
            !form.has_default)
            return false;
    }
    return true;
}

/* [temp.arg.template]/1: a type that is no name (a fundamental type's
   keyword, a template-id) names no template: this
   parameter takes no such argument, and an overload whose parameter it is
   is not viable (get<void>() and get<Trait<void>>() beside MLIR's
   TypeID::get<template <typename> class Trait>()) */
analysis_result semantic_analysis::not_a_template_name(SyntaxRef at)
{
    return ill_formed(at,
                      "a template-argument for a template template-parameter "
                      "shall be the name of a class template or an alias "
                      "template",
                      "temp.arg.template");
}

/*
 * [temp.arg.template]/1: "A template-argument for a template
 * template-parameter shall be the name of a class template or an alias
 * template, expressed as id-expression."  A class template here (as a
 * type-id the parser made of the name, or an id-expression), qualified or
 * not, or in a template's own declaration a template template-parameter;
 * /3's matching only when the parameters are the same (anything else is
 * unsupported, not judged).
 */
analysis_result semantic_analysis::template_template_argument(
    SyntaxRef at, entity_index parameter, SyntaxElement written,
    template_argument &out)
{
    /* the written name: identifier, or nested-name-specifier identifier */
    SyntaxElement name = written;
    SyntaxRef qualifier = 0;
    if (name.is(syntax_kind::type_id)) {
        /* (a pack expansion's pattern, TT...: the type-id ends in the
           ellipsis) */
        bool expansion =
            name.size() == 2 && name[1].is(preprocessing_op_or_punc::ELLIPSIS);
        if ((name.size() != 1 && !expansion) ||
            !name[0].is(syntax_kind::type_specifier_seq))
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument that is not a plain type name");
        name = name[0];
        if (name.size() != 1)
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument with several type specifiers");
        name = name[0];
        if (name.is(syntax_kind::simple_type_specifier)) {
            auto c = name;
            /* (a template-id, Trait<void>: a type) */
            if (name.size() == 1 && c[0].is(syntax_kind::simple_template_id))
                return not_a_template_name(at);
            if (name.size() != 2 ||
                !c[0].is(syntax_kind::nested_name_specifier))
                return not_supported_because(
                    at, "temp.arg.template",
                    "a template template argument with this type specifier");
            qualifier = c[0].index();
            name = c[1];
        }
    } else if (name.is(syntax_kind::qualified_id)) {
        auto c = name;
        if (!c[0].is(syntax_kind::nested_name_specifier))
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument with an unhandled qualified-id");
        qualifier = c[0].index();
        if (name.size() == 2) {
            name = c[1];
        } else if (name.size() == 3 && c[1].is(standard_keyword::template_)) {
            name = c[2];
        } else {
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument with an unhandled qualified-id");
        }
    }
    /* (a fundamental type's keyword: void) */
    if (name.is_token() && tokens[name.token()].kind == token_kind::keyword)
        return not_a_template_name(at);
    if (name.is(syntax_kind::simple_template_id))
        return not_a_template_name(at);
    if (!name.is_token() || tokens[name.token()].kind != token_kind::identifier)
        return not_supported_because(
            at, "temp.arg.template",
            "a template template argument that does not end in an identifier");
    lookup_result x;
    if (qualifier) {
        VTRY_VALUE(scope, nested_name_specifier(qualifier));
        if (scope.entity && !is_namespace(scope.entity) &&
            entity_table[scope.entity].kind != entity::Kind::class_type)
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument qualified by a non-namespace");
        x = lookup_qualified(scope.entity, tokens.identifier(name.token()),
                             lookup_filter::any);
    } else {
        x = lookup_unqualified(tokens.identifier(name.token()),
                               lookup_filter::any);
    }
    entity_index named = x.entity;
    if (!named)
        named = x.unknown_entity;
    /* (an injected-class-name names its class template here,
       [temp.local]/1) */
    template_ref a = class_template_of(named);
    if (!a)
        a = alias_template_of(named);
    /* [temp.arg.template]/1: a class, enumeration or typedef-name that is
       no template (mlir::TypeID::get<Attribute>(), beside get<Trait>) */
    if (!a && named && !x.unknown && !x.ambiguous &&
        ((entity_table[named].kind == entity::Kind::class_type &&
          !entity_table[named].instantiation) ||
         entity_table[named].kind == entity::Kind::enumeration ||
         entity_table[named].kind == entity::Kind::typedef_name))
        return not_a_template_name(at);
    if (!a || function_templates[a].primary)
        return not_supported_because(
            at, "temp.arg.template",
            "a template argument naming no primary class or alias template");
    const function_template given = function_templates[a];
    const function_template wanted =
        function_templates[entity_table[parameter].template_record];
    if (!template_parameters_match(wanted, given))
        return not_supported_because(
            at, "temp.arg.template",
            "a template template argument whose parameters do not match");
    /* [temp.arg.template]/3: "P is at least as specialized as A": a
       constrained A needs P's constraints to subsume its own
       ([temp.constr.order]); the templates of this analysis compare by
       their atoms (S<Y> with template<D> Y for template<C> P) */
    if (!given.is_parameter && template_head_constrained(given.declaration)) {
        owned_array<uint64_t> mine, theirs;
        template_ref wanted_ref = entity_table[parameter].template_record;
        function_template_atoms(wanted_ref, mine);
        function_template_atoms(a, theirs);
        bool subsumed = true;
        for (uint64_t atom : theirs) {
            bool found = false;
            for (uint64_t y : mine)
                found = found || atom == y;
            subsumed = subsumed && found;
        }
        /* (clang compares only when the parameter is constrained too) */
        if (!mine.empty() && !subsumed)
            return ill_formed(at,
                              "a template template argument whose constraints "
                              "are not subsumed by the parameter's: the "
                              "parameter is not at least as specialized as "
                              "it",
                              "temp.arg.template");
    }
    out.kind = template_argument::kind_t::template_name;
    if (given.is_parameter) {
        out.template_entity = given.entity;
        out.value = entity_table[given.entity].value;
        return analysis_result::well_formed;
    }
    out.value = given.entity.index();
    return analysis_result::well_formed;
}

/*
 * [temp.arg]/4: "When default template-arguments are used, a template
 * argument list can be empty."  [temp.param]/12: each default
 * template-argument is analysed where the arguments before it name the
 * parameters before it.
 */
analysis_result semantic_analysis::default_template_arguments(
    SyntaxRef at, template_ref template_index,
    owned_array<template_argument> &arguments, const owned_array<bool> &set)
{
    const function_template ft = function_templates[template_index];
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        if (set[i])
            continue;
        SyntaxRef node = template_parameter_nodes[ft.first_parameter + i];
        template_parameter_parts form;
        if (!template_parameter_form(node, form))
            return not_supported_because(
                at, "temp.arg", "a template parameter of no known form");
        if (!form.has_default && form.pack) {
            /* [temp.arg.explicit]/4: a trailing pack with no argument
               is an empty pack; a non-type pack of the same template
               that has elements may be typed by it (T ...A), and its
               length is then the pack's ([temp.deduct.type]/10) */
            uint32_t own =
                entity_table[template_parameter_entities[ft.first_parameter +
                                                         i]]
                    .name;
            for (uint32_t j = 0; j < ft.parameter_count; j++) {
                template_parameter_parts other;
                bool names_it = false;
                SyntaxRef declared =
                    template_parameter_nodes[ft.first_parameter + j];
                /* (the node may start after the type: T ...A) */
                token_index from = declared.first_token();
                while (from > 0 &&
                       !is_operator(tokens[from - 1],
                                    preprocessing_op_or_punc::COMMA) &&
                       !is_operator(tokens[from - 1],
                                    preprocessing_op_or_punc::LESS))
                    from--;
                for (token_index k = from; j != i && k < declared.end_token();
                     k++)
                    names_it =
                        names_it ||
                        (own && tokens[k].kind == token_kind::identifier &&
                         tokens.identifier(k) == own);
                if (!names_it)
                    continue;
                if (j != i && set[j] &&
                    template_parameter_form(
                        template_parameter_nodes[ft.first_parameter + j],
                        other) &&
                    other.pack && !other.type && !other.template_template &&
                    arguments[j].kind == template_argument::kind_t::pack &&
                    arguments[j].count)
                    return not_supported_because(
                        at, "temp.arg",
                        "a pack with no argument beside a non-type pack");
            }
            arguments[i] = make_pack({});
            continue;
        }
        if (!form.has_default) {
            if (substituting)
                return analysis_result::ill_formed;
            /* (a parameter the function's parameter list names may be
               deduced from a type the deduction here does not follow:
               void () noexcept(B)) */
            uint32_t own_name =
                entity_table[template_parameter_entities[ft.first_parameter +
                                                         i]]
                    .name;
            bool in_function_parameters = false;
            owned_array<SyntaxElement> pending;
            for (auto child : ft.declaration.elements())
                pending.append(child);
            while (!pending.empty()) {
                SyntaxElement x = pending.back();
                pending.resize(pending.size() - 1);
                if (x.is_token())
                    continue;
                if (x.is(syntax_kind::parameters_and_qualifiers)) {
                    for (token_index k = x.first_token(); k < x.end_token();
                         k++)
                        in_function_parameters =
                            in_function_parameters ||
                            (own_name &&
                             tokens[k].kind == token_kind::identifier &&
                             tokens.identifier(k) == own_name);
                    continue;
                }
                for (auto child : x.elements())
                    pending.append(child);
            }
            if (in_function_parameters)
                return not_supported_because(
                    at, "temp.arg",
                    "a parameter with no argument and no default");
            /* [temp.arg]/4: "a template argument list can be empty" only
               with defaults; [temp.deduct]/5: a parameter neither deduced
               nor defaulted has no value, and the deduction fails
               ([temp.deduct]/1) */
            return ill_formed(at,
                              "a template parameter has no argument, no "
                              "default and cannot be deduced",
                              "temp.deduct");
        }
        /* the names of the declaration that gave the default
           ([temp.param]/12, merged: they may differ from the
           definition's) */
        uint32_t names =
            template_parameter_default_names[ft.first_parameter + i];
        entity_index scope = argument_scope(names, i, arguments.data(),
                                            template_lexical_outer(ft));
        scoped_value in_scope(current_scope, scope);
        scoped_value horizon(lookup_horizon, ft.declaration.first_token());
        /* ([temp.param]/10: a later redeclaration may have given it,
           after names the first declaration did not see) */
        token_index given =
            template_parameter_nodes[ft.first_parameter + i].first_token();
        if (given > lookup_horizon)
            lookup_horizon = given;
        template_argument a;
        analysis_result r = template_argument_for(
            at, template_index, i, form.default_argument, arguments.data(), a);
        if (r != analysis_result::well_formed)
            return r;
        arguments[i] = a;
    }
    return analysis_result::well_formed;
}

} // namespace cplusplus
