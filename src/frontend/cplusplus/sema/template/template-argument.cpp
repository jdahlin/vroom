/*
 * template-argument.cpp: template arguments ([temp.arg]): which types a
 * non-type template-parameter may have ([temp.param]/6), each argument checked
 * against its parameter (type, non-type, template), the default
 * template-arguments, and the parameters' names bound to the arguments.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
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
bool SemanticAnalysis::class_parameter_before_cxx20(QualifiedType t) const
{
    return type_table[t.unqualified()].kind == Type::Kind::ClassType &&
           tokens.files.behavior.edition < StandardEdition::Cplusplus20;
}

bool SemanticAnalysis::structural_parameter_type(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    if (is_integral(t) || r.kind == Type::Kind::Enumeration)
        return true;
    if (r.kind == Type::Kind::Fundamental)
        return r.fundamental == FundamentalType::StdNullptrT;
    /* [ext:clang_bit_int], and [ext:gnu_complex] from C++20 */
    if (r.kind == Type::Kind::PointerToMember || r.kind == Type::Kind::BitInt)
        return true;
    if (r.kind == Type::Kind::Complex)
        return tokens.files.behavior.edition >= StandardEdition::Cplusplus20;
    if (r.kind == Type::Kind::ClassType)
        return !class_parameter_before_cxx20(t) && structural_class(r.entity);
    /* [temp.param]/6: "a structural type is ... an lvalue reference type"
       or a scalar type: a pointer or an lvalue reference to any type */
    return r.kind == Type::Kind::Pointer ||
           r.kind == Type::Kind::LvalueReference;
}

/* [temp.param]/6: why a non-type template-parameter is not one this
   analysis takes (its decl-specifiers, or a type that is not structural
   or not handled yet), as the reason its refusal reports */
const char *
SemanticAnalysis::parameter_refusal_reason(QualifiedType t,
                                           const Specified &sp) const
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
    if (sp.gnu_flags.without(GnuFlag::DefaultVisibility))
        return "parameter has a GNU decl-specifier";
    const struct Type &r = type_table[t.unqualified()];
    if (is_floating(t))
        return "parameter type floating-point";
    switch (r.kind) {
    case Type::Kind::ClassType:
        return "parameter type class type";
    case Type::Kind::PointerToMember:
        return "parameter type pointer to member";
    case Type::Kind::RvalueReference:
        return "parameter type rvalue reference";
    case Type::Kind::Array:
        return "parameter type array";
    case Type::Kind::Function:
        return "parameter type function";
    default:
        return "parameter type other";
    }
}

/* a non-type argument that is an object's or function's address (a
   pointer or reference parameter's) rather than a value */
bool SemanticAnalysis::address_parameter_type(QualifiedType t) const
{
    Type::Kind k = type_table[t.unqualified()].kind;
    return k == Type::Kind::Pointer || k == Type::Kind::LvalueReference;
}

/* [temp.dep.type]/9: a pack bound to the arguments of a specialization
   (make_bound_pack) one of which names a dependent type, as when an alias
   template is used with an enclosing template's parameters */
bool SemanticAnalysis::bound_pack_is_dependent(EntityIndex e) const
{
    const Entity &p = entity_table[e];
    if (p.kind != Entity::Kind::Pack)
        return false;
    for (const auto &pack_element :
         pack_elements.run(p.value, p.member_count)) {
        const Entity &x = entity_table[pack_element];
        if (x.kind == Entity::Kind::TypedefName &&
            depends_on_template_parameter(x.type))
            return true;
    }
    return false;
}

/* [temp.arg.template]/1: the name of the class or alias template a
   template_name argument gives, or none */
EntityIndex
SemanticAnalysis::template_name_of_argument(const TemplateArgument &a) const
{
    EntityIndex e = entity_index_in(a.value);
    if (!e)
        return {};
    for (uint32_t r = template_record(e).number(); r;
         r = templates_by_entity.after(r)) {
        const FunctionTemplate &t =
            function_templates[TemplateRef::from_number(r)];
        if (t.entity == e && (t.is_class || t.is_alias) && !t.primary)
            return t.name;
    }
    return 0;
}

/* the kind of the entity a non-type argument of type t, not of class type,
   binds a name to: an enumerator's for a value; for an address or null
   pointer, an entity of kind none, whose uses are address_parameter's or
   another template-argument's (template_argument_for) */
Entity::Kind SemanticAnalysis::value_argument_entity_kind(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    if (address_parameter_type(t) || r.kind == Type::Kind::PointerToMember ||
        (r.kind == Type::Kind::Fundamental &&
         r.fundamental == FundamentalType::StdNullptrT))
        return Entity::Kind::None;
    return Entity::Kind::Enumerator;
}

/* the parameter's name in scope as its argument: [temp.arg.type]'s type,
   or [temp.arg.nontype]'s value, a prvalue ([temp.param]/8) that
   enumerator_value gives as an enumerator's */
void SemanticAnalysis::bind_template_argument(EntityIndex scope,
                                              EntityIndex parameter,
                                              const TemplateArgument &a)
{
    uint32_t name = entity_table[parameter].name;
    if (a.kind == TemplateArgument::KindT::Pack && !name)
        return;
    if (a.kind == TemplateArgument::KindT::Pack) {
        /* [temp.variadic]/1: a pack of its elements' names */
        OwnedArray<EntityIndex> elements;
        for (uint32_t k = 0; k < a.count; k++) {
            const TemplateArgument x = pack_arguments[a.value + k];
            EntityIndex e = 0;
            if (x.kind == TemplateArgument::KindT::Value && x.template_entity &&
                x.count != UINT32_MAX) {
                /* a value-dependent element: the parameter it names, as
                   for an argument that is no pack (InState<kFrom> through
                   an alias whose pack is expanded: the element stays
                   kFrom, not a constant of its position) */
                elements.append(x.template_entity);
                continue;
            }
            if (x.kind == TemplateArgument::KindT::Value &&
                type_table[x.type.unqualified()].kind ==
                    Type::Kind::ClassType) {
                elements.append(entity_index_in(x.value));
                continue;
            }
            if (x.kind == TemplateArgument::KindT::Value) {
                e = entity_table.make(value_argument_entity_kind(x.type), name,
                                      scope);
                entity_table[e].value = x.value;
            } else if (x.kind == TemplateArgument::KindT::Type) {
                e = entity_table.make(Entity::Kind::TypedefName, name, scope);
            } else if (x.kind == TemplateArgument::KindT::TemplateName &&
                       x.template_entity) {
                elements.append(x.template_entity);
                continue;
            } else if (x.kind == TemplateArgument::KindT::TemplateName) {
                /* [temp.arg.template]/1: the class or alias template's
                   name, as a parameter's that is no pack */
                if (EntityIndex named = template_name_of_argument(x))
                    elements.append(named);
                continue;
            } else if (x.kind == TemplateArgument::KindT::Pack &&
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
        EntityIndex bound_pack =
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
    if (a.kind == TemplateArgument::KindT::TemplateName) {
        /* [temp.arg.template]: the class or alias template's name */
        if (EntityIndex named = template_name_of_argument(a)) {
            entity_table.bind(scope, name, named);
            if (is_template_template_parameter(parameter))
                bound_template_templates.append(
                    {.name = name, .target = named, .parameter = parameter});
        }
        return;
    }
    EntityIndex e = 0;
    const struct Type &at = type_table[a.type.unqualified()];
    if (a.kind == TemplateArgument::KindT::Value &&
        at.kind == Type::Kind::ClassType) {
        /* [temp.param]/8: the name denotes the template parameter object */
        entity_table.bind(scope, name, entity_index_in(a.value));
        return;
    }
    if (a.kind == TemplateArgument::KindT::Value) {
        e = entity_table.make(value_argument_entity_kind(a.type), name, scope);
        entity_table[e].value = a.value;
    } else {
        e = entity_table.make(Entity::Kind::TypedefName, name, scope);
    }
    entity_table[e].type = a.type;
    entity_table[e].defined = true;
    entity_table[e].argument_bound = true;
    entity_table.bind(scope, name, e);
}

size_t SemanticAnalysis::argument_scope_slot(uint32_t hash, uint32_t first_word,
                                             uint32_t words) const
{
    size_t mask = argument_scope_slots.size() - 1;
    size_t i = hash & mask;
    for (; argument_scope_slots[i]; i = (i + 1) & mask) {
        const ArgumentScopeRecord &r =
            argument_scopes[argument_scope_slots[i] - 1];
        if (r.hash == hash && r.words == words &&
            memcmp(argument_scope_keys.data() + r.first_word,
                   argument_scope_keys.data() + first_word,
                   words * sizeof(uint64_t)) == 0)
            break;
    }
    return i;
}

void SemanticAnalysis::grow_argument_scopes()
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

EntityIndex SemanticAnalysis::argument_scope(
    uint32_t first, uint32_t count, const TemplateArgument *arguments,
    EntityIndex outer, CheckedSpan<const EntityIndex> forwarded)
{
    auto first_word = argument_scope_keys.size();
    argument_scope_keys.append(static_cast<uint64_t>(first) << 32 | count);
    argument_scope_keys.append(outer.index());
    /* a template template-argument's binding is recorded each time it is
       made (bound_template_templates): its scope is not shared */
    bool shared = true;
    for (uint32_t i = 0; i < count; i++) {
        const TemplateArgument &a = arguments[i];
        uint64_t instead = 0;
        if (!forwarded.empty())
            instead = forwarded[i].index();
        if (a.kind == TemplateArgument::KindT::TemplateName)
            shared = false;
        argument_scope_keys.append(static_cast<uint64_t>(a.kind) |
                                   static_cast<uint64_t>(a.count) << 8);
        argument_scope_keys.append(static_cast<uint64_t>(a.type.cv().raw())
                                       << 32 |
                                   a.type.unqualified().index());
        argument_scope_keys.append(a.value);
        argument_scope_keys.append(a.template_entity.index() | instead << 32);
    }
    uint32_t words = argument_scope_keys.size() - first_word;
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
    EntityIndex scope = entity_table.make(Entity::Kind::BlockScope, 0, outer);
    for (uint32_t i = 0; i < count; i++) {
        EntityIndex parameter = template_parameter_entities[first + i];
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
        argument_scope_slots[slot] = argument_scopes.size();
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
        if (x.form != DependentValueForm::LogicalAnd &&
            x.form != DependentValueForm::LogicalOr && op.is(x.op))
            return dependent_value_code(x.form);
    return 0;
}

/* whether dependent value e is the one of an expression's structure
   (dependent_value_entity: expression_structure, one entity per structure,
   [temp.over.link]/5), not one of the forms keyed otherwise (sizeof(T) by
   its type) nor one made fresh for an expression kept only as written */
bool SemanticAnalysis::structured_dependent_value(EntityIndex e)
{
    if (entity_table[e].value)
        return false;
    for (EntityIndex d : dependent_values_like(0, entity_table[e].name))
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

SemanticAnalysis::DependentValueRange
SemanticAnalysis::dependent_values_like(uint64_t value, uint32_t name)
{
    dependent_values_by_key.update(dependent_values, [&](EntityIndex e) {
        return dependent_value_bucket(entity_table[e].value,
                                      entity_table[e].name);
    });
    return {.chains = dependent_values_by_key,
            .values = dependent_values,
            .head = dependent_values_by_key.first(
                dependent_value_bucket(value, name))};
}

static size_t dependent_value_typed_bucket(uint64_t value, uint32_t name,
                                           QualifiedType type)
{
    uint64_t h = (value ^ (static_cast<uint64_t>(name) << 40) ^ name ^
                  (static_cast<uint64_t>(type.bits) << 20)) *
                 0x9E3779B97F4A7C15u;
    return h >> 48;
}

SemanticAnalysis::DependentValueRange
SemanticAnalysis::dependent_values_typed(uint64_t value, uint32_t name,
                                         QualifiedType type)
{
    dependent_values_by_type.update(dependent_values, [&](EntityIndex e) {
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
EntityIndex SemanticAnalysis::dependent_value_entity(SyntaxElement written)
{
    EntityIndex e = dependent_value_structure(written);
    /* (no structure above: the expression as written, with the names an
       alias template's instantiation bound in it, which mangling spells
       ([abi:expressions]): a dependent_written type the entity's) */
    if (!entity_table[e].value && !entity_table[e].type.unqualified() &&
        !written.is_token())
        entity_table[e].type =
            QualifiedType::make(dependent_written_type(written, true), cv_none);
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
    bool of_value = value_parameter_in(written) != EntityIndex();
    if (!of_value &&
        !names_dependent_entity(first_token(written), written.end_token()))
        return e;
    uint32_t structure = expression_structure(written);
    /* (one of a type parameter's: one entity per structure and spelling,
       for the spelling is what mangling writes, the type parameter by its
       name in the template being mangled (sizeof...(Args) of one template
       and sizeof...(_Tp) of another are one structure); entities of one
       structure are equivalent all the same (same_dependent_structure)) */
    EntityIndex d = expression_nodes[structure].dependent_value;
    if (d && (of_value || entity_table[d].type == entity_table[e].type))
        return d;
    if (d) {
        for (EntityIndex o : dependent_values_like(0, structure))
            if (!entity_table[o].value && entity_table[o].name == structure &&
                entity_table[o].type == entity_table[e].type)
                return o;
    }
    if (of_value)
        entity_table.set(entity_table[e], &EntityDetails::expression,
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
bool SemanticAnalysis::same_dependent_structure(EntityIndex e,
                                                EntityIndex f) const
{
    return entity_table[e].name == entity_table[f].name;
}

EntityIndex SemanticAnalysis::dependent_value_structure(SyntaxElement written)
{
    while (SyntaxElement inner =
               written.parenthesized_or_this().parenthesized().expression())
        written = inner;
    /* [expr.prim.fold]/2: ( pattern && ... ) over a pack an alias
       template's instantiation bound: pattern(e0) && (pattern(e1) && ...),
       the elements' own value-dependent expressions (likewise ||) */
    FoldExpressionUnaryRightFold fold =
        written.fold_expression().unary_right_fold();
    if (fold && (fold.op().is(PreprocessingOpOrPunc::AmpersandAmpersand) ||
                 fold.op().is(PreprocessingOpOrPunc::BarBar))) {
        uint64_t code = dependent_value_code(DependentValueForm::LogicalAnd);
        if (fold.op().is(PreprocessingOpOrPunc::BarBar))
            code = dependent_value_code(DependentValueForm::LogicalOr);
        SyntaxElement pattern = fold.pattern();
        uint32_t times = 0;
        bool own = false;
        EntityIndex none =
            entity_table.make(Entity::Kind::DependentValue, 0, 0);
        if (!expansion_count(first_token(pattern), pattern.end_token(), times,
                             own) ||
            own || times < 2)
            return none;
        OwnedArray<EntityIndex> parts;
        for (uint32_t k = 0; k < times; k++) {
            ExpansionScope scope(*this, true, k);
            EntityIndex part = dependent_value_entity(pattern);
            if (!entity_table[part].value)
                return none;
            parts.append(part);
        }
        EntityIndex acc = parts[times - 1];
        for (uint32_t k = times - 1; k-- > 0;) {
            EntityIndex found = 0;
            for (EntityIndex d : dependent_values_like(code, acc.index()))
                if (entity_table[d].value == code &&
                    entity_table[d].enclosing == parts[k] &&
                    entity_table[d].name == acc.index())
                    found = d;
            if (!found) {
                found = entity_table.make(Entity::Kind::DependentValue, 0, 0);
                entity_table[found].enclosing = parts[k];
                entity_table[found].name = acc.index();
                entity_table[found].value = code;
                dependent_values.append(found);
            }
            acc = found;
        }
        return acc;
    }
    EntityIndex e = entity_table.make(Entity::Kind::DependentValue, 0, 0);
    uint64_t binary = 0;
    if (written.size() == 3) {
        if (written.is(SyntaxKind::LogicalAndExpression))
            binary = dependent_value_code(DependentValueForm::LogicalAnd);
        else if (written.is(SyntaxKind::LogicalOrExpression))
            binary = dependent_value_code(DependentValueForm::LogicalOr);
        else if (written.is(SyntaxKind::RelationalExpression) ||
                 written.is(SyntaxKind::EqualityExpression))
            binary =
                dependent_comparison_value(cplusplus::binary_of(written).op);
    }
    if (binary) {
        BinaryParts operands = cplusplus::binary_of(written);
        EntityIndex lhs = dependent_value_entity(operands.left);
        EntityIndex rhs = dependent_value_entity(operands.right);
        if (!entity_table[lhs].value || !entity_table[rhs].value)
            return e;
        for (EntityIndex d : dependent_values_like(binary, rhs.index()))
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
    UnaryOperationOfType measured = written.unary_operation().of_type();
    if (measured && measured.keyword().is(StandardKeyword::Sizeof)) {
        size_t unsupported_before = unsupported.size();
        QualifiedType t;
        AnalysisResult r = type_id(measured.type()).into(t);
        unsupported.resize(unsupported_before);
        if (r != AnalysisResult::WellFormed)
            return e;
        for (EntityIndex d : dependent_values_like(
                 dependent_value_code(DependentValueForm::SizeofType), 0))
            if (entity_table[d].value ==
                    dependent_value_code(DependentValueForm::SizeofType) &&
                entity_table[d].type == t)
                return d;
        entity_table[e].type = t;
        entity_table[e].value =
            dependent_value_code(DependentValueForm::SizeofType);
        dependent_values.append(e);
        return e;
    }
    if (written.is_token() && written.keyword() == StandardKeyword::Nullptr) {
        const uint64_t code =
            dependent_value_code(DependentValueForm::NullptrLiteral);
        for (EntityIndex d : dependent_values_like(code, 0))
            if (entity_table[d].value == code)
                return d;
        entity_table[e].value = code;
        dependent_values.append(e);
        return e;
    }
    if (written.is_token()) {
        OwnedBuffer sp;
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
            for (EntityIndex d : dependent_values_like(
                     dependent_value_code(DependentValueForm::IntegerLiteral),
                     v))
                if (entity_table[d].value ==
                        dependent_value_code(
                            DependentValueForm::IntegerLiteral) &&
                    entity_table[d].name == v)
                    return d;
            entity_table[e].name = v;
            entity_table[e].value =
                dependent_value_code(DependentValueForm::IntegerLiteral);
            dependent_values.append(e);
            return e;
        }
    }
    PostfixOperationCall call = written.postfix_operation().call();
    if (call && !call.arguments() &&
        call.callee().is(SyntaxKind::QualifiedId)) {
        SyntaxElement qid = call.callee();
        QualifierSegments path(qid.qualified_id().nested_name_specifier());
        SyntaxElement last = last_element(qid.elements());
        if (qid.size() == 2 && path.single() && path.names[0].is_identifier() &&
            last.is_identifier()) {
            LookupResult lx = lookup_unqualified(
                tokens.identifier(path.names[0].token()), LookupFilter::Any);
            if (lx.entity &&
                entity_table[lx.entity].kind == Entity::Kind::TypedefName) {
                QualifiedType t = entity_table[lx.entity].type;
                uint32_t name = tokens.identifier(last.token());
                for (EntityIndex d : dependent_values_like(
                         dependent_value_code(DependentValueForm::MemberCall),
                         name))
                    if (entity_table[d].value ==
                            dependent_value_code(
                                DependentValueForm::MemberCall) &&
                        entity_table[d].type == t &&
                        entity_table[d].name == name)
                        return d;
                entity_table[e].type = t;
                entity_table[e].name = name;
                entity_table[e].value =
                    dependent_value_code(DependentValueForm::MemberCall);
                dependent_values.append(e);
                return e;
            }
        }
    }
    /* Q<args>::template f<args>(): [abi:expressions]' call of an
       <unresolved-name>, Q the qualifier's class (libc++'s
       __check_pair_construction<_T1, _T2>::template
       __is_pair_constructible<_U1, _U2>()) */
    PostfixOperationCall nullary = written.postfix_operation().call();
    if (nullary && !nullary.arguments() &&
        nullary.callee().is(SyntaxKind::QualifiedId)) {
        SyntaxElement qid = nullary.callee();
        SyntaxElement member = last_element(qid.elements());
        QualifiedIdWritten parts = qid.qualified_id().written();
        QualifierSegments path(qid.qualified_id().nested_name_specifier());
        if (parts && path.single() &&
            path.names[0].is(SyntaxKind::SimpleTemplateId) &&
            member.is(SyntaxKind::SimpleTemplateId) &&
            first_element(member.elements()).is_identifier()) {
            size_t unsupported_before = unsupported.size();
            TypeIndex q = 0;
            AnalysisResult r = template_type(path.names[0], 0, false, q);
            unsupported.resize(unsupported_before);
            OwnedArray<QualifiedType> arguments;
            if (r != AnalysisResult::WellFormed ||
                (type_table[q].kind != Type::Kind::ClassType &&
                 type_table[q].kind != Type::Kind::Dependent) ||
                !written_type_arguments(member, arguments))
                return e;
            /* [impl.clang] an alias template as Q is mangled by its name
               and arguments as written: the expression is kept as written */
            EntityIndex named = type_table[q].entity;
            if (!named || entity_table[named].name !=
                              tokens.identifier(path.names[0].first_token()))
                return e;
            QualifiedType type = QualifiedType::make(q, cv_none);
            uint32_t name = tokens.identifier(member.first_token());
            for (EntityIndex d : dependent_values_like(
                     dependent_value_code(
                         DependentValueForm::MemberTemplateCall),
                     name)) {
                const Entity &x = entity_table[d];
                if (x.value != dependent_value_code(
                                   DependentValueForm::MemberTemplateCall) ||
                    x.type != type || x.name != name ||
                    x.member_count != arguments.size())
                    continue;
                bool same = true;
                for (auto [i, argument] :
                     enumerate(dependent_value_arguments.run(x.first_member,
                                                             x.member_count)))
                    if (!(argument == arguments[i]))
                        same = false;
                if (same)
                    return d;
            }
            entity_table[e].type = type;
            entity_table[e].name = name;
            entity_table[e].value =
                dependent_value_code(DependentValueForm::MemberTemplateCall);
            entity_table[e].first_member = dependent_value_arguments.size();
            entity_table[e].member_count = arguments.size();
            for (QualifiedType a : arguments) {
                dependent_value_arguments.append(a);
                dependent_value_template_names.append(EntityIndex{});
            }
            dependent_values.append(e);
            return e;
        }
    }
    bool negated = false;
    UnaryOperationPrefix inverted = written.unary_operation().prefix();
    if (inverted && inverted.op().is(PreprocessingOpOrPunc::Exclamation)) {
        negated = true;
        written = inverted.operand();
    }
    /* an alias template's parameter bound to such an argument: that
       argument */
    if (!negated && written.is_token() && written.is_identifier()) {
        LookupResult x = lookup_unqualified(tokens.identifier(written.token()),
                                            LookupFilter::Any);
        if (x.entity &&
            entity_table[x.entity].kind == Entity::Kind::DependentValue)
            return x.entity;
    }
    if (written.is(SyntaxKind::SimpleTemplateId))
        return dependent_variable_specialization(written, e, negated);
    if (!written.is(SyntaxKind::QualifiedId) || written.size() != 2)
        return e;
    SyntaxElement qualifier = written.qualified_id().nested_name_specifier();
    SyntaxElement member = last_element(written.elements());
    if (!qualifier)
        return e;
    /* ns::v<args> */
    QualifierSegments path(qualifier.nested_name_specifier());
    if (path.single() && path.names[0].is_identifier() &&
        member.is(SyntaxKind::SimpleTemplateId)) {
        LookupResult ns = lookup_unqualified(
            tokens.identifier(path.names[0].token()), LookupFilter::Any);
        if (ns.entity &&
            entity_table[ns.entity].kind == Entity::Kind::NamespaceEntity)
            return dependent_variable_specialization(member, e, negated,
                                                     ns.entity);
        return e;
    }
    EntityIndex ns_scope = 0;
    uint32_t ns_depth = 0;
    SyntaxElement spec_node;
    /* the template-id's position in the qualifier, and the name of one
       member class (C<args>::type::name) between it and the member */
    size_t spec_at = 0;
    uint32_t level = 0;
    size_t count = path.names.size();
    if (count)
        spec_at = count - 1;
    if (count >= 2 && path.names[spec_at].is_identifier() &&
        path.names[spec_at - 1].is(SyntaxKind::SimpleTemplateId)) {
        level = tokens.identifier(path.names[spec_at].token()) + 1;
        spec_at--;
    }
    if (count && path.names[spec_at].is(SyntaxKind::SimpleTemplateId)) {
        bool qualified = path.global;
        EntityIndex scope = 0;
        for (size_t i = 0; i < spec_at; i++) {
            if (!path.names[i].is_identifier())
                return e;
            uint32_t name = tokens.identifier(path.names[i].token());
            LookupResult ns;
            if (qualified)
                ns = lookup_qualified(scope, name, LookupFilter::Any);
            else
                ns = lookup_unqualified(name, LookupFilter::Any);
            if (!ns.entity ||
                entity_table[ns.entity].kind != Entity::Kind::NamespaceEntity)
                return e;
            scope = ns.entity;
            qualified = true;
            ns_depth++;
        }
        ns_scope = scope;
        spec_node = path.names[spec_at];
    } else {
        return e;
    }
    if (!member.is_token() ||
        tokens[member.token()].kind != TokenKind::Identifier)
        return e;
    /* (its own unsupported records: the argument stays value-dependent) */
    size_t unsupported_before = unsupported.size();
    TypeIndex q = 0;
    AnalysisResult r = template_type(spec_node, ns_scope, ns_scope != 0, q);
    unsupported.resize(unsupported_before);
    /* (an alias template's specialization: clang mangles the qualifier
       as written, the alias's name and arguments) */
    uint32_t alias = 0;
    OwnedArray<QualifiedType> alias_arguments;
    OwnedArray<EntityIndex> alias_template_names;
    if (r == AnalysisResult::WellFormed && !level &&
        first_element(spec_node.elements()).is_identifier()) {
        LookupResult found;
        uint32_t id = tokens.identifier(spec_node.first_token());
        if (ns_scope)
            found = lookup_qualified(ns_scope, id, LookupFilter::Any);
        else
            found = lookup_unqualified(id, LookupFilter::Any);
        EntityIndex held = found.entity;
        if (!held)
            held = found.unknown_entity;
        if (held && alias_template_of(held) &&
            written_type_arguments(spec_node, alias_arguments,
                                   alias_template_names))
            alias = id + 1;
    }
    if (r == AnalysisResult::WellFormed && alias &&
        (type_table[q].kind == Type::Kind::Dependent ||
         type_table[q].kind == Type::Kind::ClassType)) {
        QualifiedType type = QualifiedType::make(q, cv_none);
        uint32_t name = tokens.identifier(member.token());
        uint64_t value = dependent_value_alias |
                         dependent_value_code(DependentValueForm::Member);
        if (negated)
            value |= dependent_value_negated;
        if (ns_depth > 1)
            value |= static_cast<uint64_t>(ns_depth) << 8;
        value |= static_cast<uint64_t>(alias) << 32;
        for (EntityIndex d : dependent_values_typed(value, name, type))
            if (entity_table[d].type == type && entity_table[d].name == name &&
                entity_table[d].value == value &&
                entity_table[d].enclosing == ns_scope)
                return d;
        entity_table[e].type = type;
        entity_table[e].name = name;
        entity_table[e].value = value;
        entity_table[e].enclosing = ns_scope;
        entity_table[e].first_member = dependent_value_arguments.size();
        entity_table[e].member_count = alias_arguments.size();
        for (size_t i = 0; i < alias_arguments.size(); i++) {
            dependent_value_arguments.append(alias_arguments[i]);
            dependent_value_template_names.append(alias_template_names[i]);
        }
        dependent_values.append(e);
        return e;
    }
    if (r == AnalysisResult::WellFormed &&
        type_table[q].kind == Type::Kind::ClassType && !level)
        return static_member_value_entity(type_table[q].entity,
                                          tokens.identifier(member.token()), e,
                                          negated);
    if (r != AnalysisResult::WellFormed ||
        type_table[q].kind != Type::Kind::Dependent ||
        entity_table[type_table[q].entity].kind !=
            Entity::Kind::TemplateSpecialization)
        return e;
    QualifiedType type = QualifiedType::make(q, cv_none);
    uint32_t name = tokens.identifier(member.token());
    uint64_t value = dependent_value_code(DependentValueForm::Member);
    if (negated)
        value |= dependent_value_negated;
    if (ns_depth > 1)
        value |= static_cast<uint64_t>(ns_depth) << 8;
    /* (the member class's name, plus one, in the upper half) */
    value |= static_cast<uint64_t>(level) << 32;
    /* [impl.clang] the unresolved name has the template arguments written,
       not the specialization's defaulted ones: their number, in
       member_count */
    OwnedArray<SyntaxElement> spec_arguments;
    template_arguments_written(spec_node, spec_arguments);
    uint32_t written_count = spec_arguments.size();
    for (EntityIndex d : dependent_values_typed(value, name, type))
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
bool SemanticAnalysis::written_type_arguments(
    SyntaxElement id, OwnedArray<QualifiedType> &out,
    Optional<OwnedArray<EntityIndex> &> template_names)
{
    OwnedArray<SyntaxElement> written;
    template_arguments_written(id, written);
    for (SyntaxElement a : written) {
        if (a.is(PreprocessingOpOrPunc::Comma))
            continue;
        if (!a.is(SyntaxKind::TypeId))
            return false;
        size_t unsupported_before = unsupported.size();
        QualifiedType t;
        AnalysisResult r = type_id(a).into(t);
        unsupported.resize(unsupported_before);
        if (r != AnalysisResult::WellFormed) {
            /* [temp.arg.template]/1: a class or alias template's name
               alone (LLVM's is_detected<HasByteSwapT, T>), not a template
               template-parameter */
            EntityIndex named{};
            SyntaxElement only = first_element(a.elements());
            if (template_names && a.size() == 1 && only.is_node() &&
                only.size() == 1 &&
                first_element(only.elements()).is_identifier()) {
                LookupResult found = lookup_unqualified(
                    tokens.identifier(only.first_token()), LookupFilter::Any);
                named = found.entity;
                if (!named)
                    named = found.unknown_entity;
            }
            if (!named || entity_table[named].argument_bound ||
                (!alias_template_of(named) && !class_template_of(named)))
                return false;
            out.append(QualifiedType());
            template_names->append(named);
            continue;
        }
        out.append(t);
        if (template_names)
            template_names->append(EntityIndex{});
    }
    return true;
}

/* an operand of a value-dependent argument that is not dependent itself:
   C<args>::name of a class known once the enclosing class template's
   arguments are (fp<R>::value in a member of D<long>), a static data
   member, which [abi:mangle.template-arg] spells as an external name,
   L_Z <encoding> E (dependent_value_form::static_member, logical_not
   around it for [!]); e if it is not one */
EntityIndex SemanticAnalysis::static_member_value_entity(EntityIndex c,
                                                         uint32_t name,
                                                         EntityIndex e,
                                                         bool negated)
{
    size_t unsupported_before = unsupported.size();
    LookupResult x = lookup_qualified(c, name, LookupFilter::Any);
    unsupported.resize(unsupported_before);
    if (!x.entity || entity_table[x.entity].kind != Entity::Kind::Variable ||
        entity_table[x.entity].nonstatic_member)
        return e;
    EntityIndex member = 0;
    for (EntityIndex d : dependent_values_like(
             dependent_value_code(DependentValueForm::StaticMember),
             x.entity.index()))
        if (entity_table[d].value ==
                dependent_value_code(DependentValueForm::StaticMember) &&
            entity_table[d].name == x.entity.index())
            member = d;
    if (!member) {
        member = e;
        entity_table[member].name = x.entity.index();
        entity_table[member].value =
            dependent_value_code(DependentValueForm::StaticMember);
        dependent_values.append(member);
    }
    if (!negated)
        return member;
    for (EntityIndex d : dependent_values_like(
             dependent_value_code(DependentValueForm::LogicalNot), 0))
        if (entity_table[d].value ==
                dependent_value_code(DependentValueForm::LogicalNot) &&
            entity_table[d].enclosing == member)
            return d;
    EntityIndex n = entity_table.make(Entity::Kind::DependentValue, 0, 0);
    entity_table[n].enclosing = member;
    entity_table[n].value =
        dependent_value_code(DependentValueForm::LogicalNot);
    dependent_values.append(n);
    return n;
}

/* [temp.dep.constexpr]/2: the entity the identifier at t of the expression
   starting at first names, if naming it makes the expression
   value-dependent: a template parameter, or an entity whose type depends
   on one (0 if it does not) */
EntityIndex SemanticAnalysis::dependent_entity_named(TokenIndex t,
                                                     TokenIndex first)
{
    LookupResult x =
        lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
    EntityIndex e = x.entity;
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
    if (entity_table[e].kind == Entity::Kind::Pack && t >= first + 3 &&
        tokens[t - 1].kind == TokenKind::OperatorOrPunctuator &&
        preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc) ==
            PreprocessingOpOrPunc::LeftParenthesis &&
        tokens[t - 2].kind == TokenKind::OperatorOrPunctuator &&
        preprocessing_op_or_punc_primary(tokens[t - 2].op_or_punc) ==
            PreprocessingOpOrPunc::Ellipsis &&
        this->syntax_parser.keyword_of(tokens[t - 3]) ==
            StandardKeyword::Sizeof)
        return 0;
    const Entity &named = entity_table[e];
    /* (or an alias template's parameter bound to such an argument) */
    if ((named.kind == Entity::Kind::None && named.template_record &&
         !named.held_by_template) ||
        is_template_template_parameter(e) ||
        named.kind == Entity::Kind::DependentValue ||
        bound_pack_is_dependent(e))
        return e;
    if (named.kind != Entity::Kind::None &&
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
EntityIndex SemanticAnalysis::dependent_variable_specialization(
    SyntaxRef id, EntityIndex e, bool negated, EntityIndex scope)
{
    if (id.size() < 3 || !first_element(id.elements()).is_identifier())
        return e;
    LookupResult x;
    if (scope)
        x = lookup_qualified(scope, tokens.identifier(id.first_token()),
                             LookupFilter::Any);
    else
        x = lookup_unqualified(tokens.identifier(id.first_token()),
                               LookupFilter::Any);
    EntityIndex named = x.entity;
    if (!named)
        named = x.unknown_entity;
    TemplateRef vt = variable_template_of(named);
    if (!vt)
        return e;
    size_t unsupported_before = unsupported.size();
    OwnedArray<TemplateArgument> arguments;
    AnalysisResult r = template_id_arguments(id, vt, arguments);
    unsupported.resize(unsupported_before);
    if (r != AnalysisResult::WellFormed)
        return e;
    bool dependent = false;
    for (const TemplateArgument &a : arguments)
        if (a.kind == TemplateArgument::KindT::Pack ||
            depends_on_template_parameter(a.type) || a.template_entity)
            dependent = true;
    if (!dependent)
        return e;
    EntityIndex v = function_templates[vt].entity;
    EntityIndex s = 0;
    const RecordChains &chains = instantiations_of_templates();
    for (uint32_t n = chains.first(v); n; n = chains.after(n)) {
        const InstantiationRecord &i =
            instantiations[InstantiationRef::from_number(n)];
        if (i.argument_count != arguments.size() || !i.specialization ||
            entity_table[i.specialization].kind !=
                Entity::Kind::TemplateSpecialization)
            continue;
        bool same = true;
        for (uint32_t k = 0; k < i.argument_count && same; k++)
            same = template_arguments[i.first_argument + k] == arguments[k];
        if (same)
            s = i.specialization;
    }
    if (!s) {
        InstantiationRecord record;
        record.template_entity = v;
        record.first_argument = template_arguments.size();
        record.argument_count = arguments.size();
        for (const TemplateArgument &a : arguments)
            template_arguments.append(a);
        s = entity_table.make(Entity::Kind::TemplateSpecialization,
                              entity_table[v].name, entity_table[v].enclosing);
        entity_table[s].type = QualifiedType::make(
            type_table.of_entity(Type::Kind::Dependent, s), cv_none);
        entity_table[s].instantiation =
            InstantiationRef::at(instantiations.size());
        record.specialization = s;
        instantiations.append(record);
    }
    QualifiedType type = entity_table[s].type;
    uint64_t value =
        dependent_value_code(DependentValueForm::VariableSpecialization);
    if (negated)
        value |= dependent_value_negated;
    for (EntityIndex d : dependent_values_like(value, 0))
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
EntityIndex
SemanticAnalysis::template_lexical_outer(const FunctionTemplate &ft) const
{
    if (ft.friend_class)
        return ft.friend_class;
    return entity_table[ft.entity].enclosing;
}

AnalysisResult SemanticAnalysis::substituted_parameter_type(
    TemplateRef template_index, uint32_t position,
    const TemplateArgument *before, QualifiedType &type, uint32_t pack_element)
{
    const FunctionTemplate ft = function_templates[template_index];
    SyntaxRef node = template_parameter_nodes[ft.first_parameter + position];
    TemplateParameterParts form;
    if (!template_parameter_form(node, form))
        return not_supported_because(
            node, "temp.param",
            "a non-type template parameter of an unhandled form");
    EntityIndex scope = argument_scope(ft.first_parameter, position, before,
                                       template_lexical_outer(ft));
    ScopedValue in_scope(current_scope, scope);
    ScopedValue horizon(lookup_horizon, horizon_of(ft.declaration));
    SyntaxElement specifiers = first_element(node.elements());
    uint32_t pack_count = 0;
    bool expanded_pack =
        form.pack && expansion_count(specifiers.first_token(),
                                     specifiers.end_token(), pack_count);
    if (expanded_pack && pack_element >= pack_count)
        return ill_formed(node,
                          "too many template arguments for expanded non-type "
                          "template parameter pack",
                          "temp.arg");
    AnalysisResult r = AnalysisResult::WellFormed;
    QualifiedType t;
    {
        ExpansionScope exp(*this, expanded_pack, pack_element);
        Specified sp;
        r = decl_specifier_seq(specifiers, sp, false);
        t = sp.type;
        if (r == AnalysisResult::WellFormed && form.has_declarator) {
            DeclaratorMeaning dm;
            FlagSet pack(pack_declarator, true);
            r = declarator(node, form.declarator, t, dm);
        }
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    type = QualifiedType::make(t.unqualified(), cv_none);
    /* [temp.param]/8: "A non-type template-parameter of type 'array of T'
       or 'function type T' is adjusted to be of type 'pointer to T'." */
    const struct Type &adjusted = type_table[type.unqualified()];
    if (adjusted.kind == Type::Kind::Array)
        type = QualifiedType::make(type_table.pointer_to(adjusted.operand),
                                   cv_none);
    else if (adjusted.kind == Type::Kind::Function)
        type = QualifiedType::make(type_table.pointer_to(type), cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [temp.arg.template]/3: "A template-argument matches a template
 * template-parameter P when P is at least as specialized as the
 * template-argument A": each of P's non-type parameters, its type with the
 * earlier arguments of the template P belongs to substituted, gives A's a
 * value A's type takes, a converted constant expression ([expr.const]/10:
 * no narrowing conversion): the same type, or an integral one that A's
 * type holds every value of.  Templates of non-type parameters and no
 * packs; anything else is not judged here.
 */
bool SemanticAnalysis::template_parameters_accept(
    const FunctionTemplate &wanted, const FunctionTemplate &given,
    TemplateRef outer, uint32_t position, const TemplateArgument *before,
    bool &narrowing)
{
    narrowing = false;
    if (!outer || wanted.parameter_count != given.parameter_count)
        return false;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    /* whether every value of type from is one of type to */
    auto holds = [&](QualifiedType from, QualifiedType to) {
        if (from.unqualified() == to.unqualified())
            return true;
        const struct Type &f = type_table[from.unqualified()];
        const struct Type &t = type_table[to.unqualified()];
        if (f.kind != Type::Kind::Fundamental ||
            t.kind != Type::Kind::Fundamental ||
            !fundamental_type_is_integral(f.fundamental) ||
            !fundamental_type_is_integral(t.fundamental) ||
            t.fundamental == FundamentalType::Bool)
            return false;
        if (f.fundamental == FundamentalType::Bool)
            return true;
        unsigned fw = fundamental_type_width(b, f.fundamental);
        unsigned tw = fundamental_type_width(b, t.fundamental);
        bool fs = fundamental_type_is_signed(b, f.fundamental);
        bool ts = fundamental_type_is_signed(b, t.fundamental);
        if (fs == ts)
            return tw >= fw;
        return !fs && tw > fw;
    };
    /* (non-type parameters alone, whose types name the template's earlier
       parameters only: P's own type parameters are not substituted here) */
    for (uint32_t i = 0; i < wanted.parameter_count; i++) {
        uint32_t wi = wanted.first_parameter + i;
        uint32_t gi = given.first_parameter + i;
        if (template_parameter_is_pack(wi) || template_parameter_is_pack(gi) ||
            entity_table[template_parameter_entities[wi]].kind !=
                Entity::Kind::None ||
            entity_table[template_parameter_entities[gi]].kind !=
                Entity::Kind::None)
            return false;
    }
    const FunctionTemplate ft = function_templates[outer];
    EntityIndex scope = argument_scope(ft.first_parameter, position, before,
                                       template_lexical_outer(ft));
    for (uint32_t i = 0; i < wanted.parameter_count; i++) {
        const Entity &x =
            entity_table[template_parameter_entities[wanted.first_parameter +
                                                     i]];
        const Entity &y =
            entity_table[template_parameter_entities[given.first_parameter +
                                                     i]];
        if (depends_on_template_parameter(y.type))
            return false;
        QualifiedType from = x.type;
        if (depends_on_template_parameter(from)) {
            SyntaxRef node =
                template_parameter_nodes[wanted.first_parameter + i];
            TemplateParameterParts form;
            if (!template_parameter_form(node, form) || form.has_declarator)
                return false;
            size_t u = unsupported.size();
            Specified sp;
            AnalysisResult r = AnalysisResult::WellFormed;
            {
                DiagnosticsSuppressedIf hush(diagnostics, true);
                ScopedValue in_scope(current_scope, scope);
                ScopedValue horizon(lookup_horizon, horizon_of(ft.declaration));
                r = decl_specifier_seq(first_element(node.elements()), sp,
                                       false);
            }
            unsupported.resize(u);
            if (r != AnalysisResult::WellFormed ||
                depends_on_template_parameter(sp.type))
                return false;
            from = sp.type;
        }
        if (!holds(from, y.type)) {
            const struct Type &f = type_table[from.unqualified()];
            const struct Type &t = type_table[y.type.unqualified()];
            narrowing = f.kind == Type::Kind::Fundamental &&
                        t.kind == Type::Kind::Fundamental &&
                        fundamental_type_is_integral(f.fundamental) &&
                        fundamental_type_is_integral(t.fundamental);
            return false;
        }
    }
    return true;
}

/*
 * [temp.arg.type]/1: "A template-argument for a template-parameter which
 * is a type shall be a type-id."  [temp.arg.nontype]/2: "A template-argument
 * for a non-type template-parameter shall be a converted constant
 * expression of the type of the template-parameter" (integral here).
 */
AnalysisResult SemanticAnalysis::template_argument_for(
    SyntaxRef at, TemplateRef template_index, uint32_t position,
    SyntaxElement written, const TemplateArgument *before,
    TemplateArgument &out, uint32_t pack_element)
{
    const FunctionTemplate ft = function_templates[template_index];
    EntityIndex p = template_parameter_entities[ft.first_parameter + position];
    out = TemplateArgument();
    if (entity_table[p].kind == Entity::Kind::TemplateEntity)
        return template_template_argument(at, p, written, out, template_index,
                                          position, before);
    if (entity_table[p].kind == Entity::Kind::TypedefName) {
        if (written.is(SyntaxKind::QualifiedId)) {
            TypeIndex qt = 0;
            Qualifiers cv = cv_none;
            VTRY(qr, qualified_type_name(written, qt, cv));
            out.type = QualifiedType::make(qt, cv);
            return AnalysisResult::WellFormed;
        }
        /* [temp.arg]/2: "an ambiguity between a type-id and an expression
           is resolved to a type-id": a name the parser did not know for a
           type (a member class defined outside its class template naming
           another in its base-clause) */
        if (written.is_token() && written.is_identifier()) {
            LookupResult named = lookup_unqualified(
                tokens.identifier(written.token()), LookupFilter::Any);
            EntityIndex t = named.entity;
            if (t && !named.ambiguous &&
                (entity_table[t].kind == Entity::Kind::ClassType ||
                 entity_table[t].kind == Entity::Kind::Enumeration ||
                 entity_table[t].kind == Entity::Kind::TypedefName)) {
                used(written.token(), t);
                out.type = entity_table[t].type;
                if (entity_table[t].kind != Entity::Kind::TypedefName)
                    out.type =
                        QualifiedType::make(out.type.unqualified(), cv_none);
                return AnalysisResult::WellFormed;
            }
        }
        /* [temp.arg.type]/1: "A template-argument for a template
           template-parameter..." is a type-id for a type parameter: a
           literal names no type */
        if (written.is_token() &&
            tokens[written.token()].kind == TokenKind::Literal)
            return ill_formed(at,
                              "a literal is not a type, the template argument "
                              "of a type parameter",
                              "temp.arg.type");
        if (!written.is(SyntaxKind::TypeId))
            return ill_formed(at,
                              "a type template argument that is not a type-id",
                              "temp.arg");
        placeholder_forbidden = "in a template argument";
        return type_id(written).into(out.type);
    }
    /* [temp.arg]/2: what may be a type-id is one, and [temp.arg.nontype]/1:
       a non-type parameter's argument is an expression (clang's "template
       argument for non-type template parameter must be an expression") */
    if (written.is(SyntaxKind::TypeId))
        return ill_formed(at,
                          "the template argument of a non-type template "
                          "parameter shall be an expression, not a type-id",
                          "temp.arg");
    QualifiedType to = entity_table[p].type;
    /* ([dcl.type.auto.deduct]/4: auto* is a placeholder parameter too,
       its argument's whole type deduced and then checked below) */
    bool placeholder_to =
        (type_table[to.unqualified()].kind == Type::Kind::Placeholder ||
         (type_table[to.unqualified()].kind == Type::Kind::Pointer &&
          contains_placeholder(to))) &&
        !to.cv();
    /* [temp.param]/4: a parameter whose type is an earlier type parameter
       of the template (template <class T, T v>): that argument's type, the
       cv-qualifiers ignored (/6) */
    uint32_t typed_by = own_type_parameter_position(
        to, entity_table[p].enclosing, ft.first_parameter);
    if (typed_by != UINT32_MAX) {
        if (!before || typed_by >= position ||
            before[typed_by].kind != TemplateArgument::KindT::Type)
            return not_supported_because(
                at, "temp.arg.nontype",
                "a parameter typed by a type parameter with no argument yet");
        to = QualifiedType::make(before[typed_by].type.unqualified(), cv_none);
        /* [temp.param]/10: a parameter of type "array of T" or of
           function type T is adjusted to "pointer to T" (its argument's
           linkage before C++17 is checked as a pointer parameter's) */
        if (type_table[to.unqualified()].kind == Type::Kind::Function)
            to = QualifiedType::make(type_table.pointer_to(to), cv_none);
        else if (type_table[to.unqualified()].kind == Type::Kind::Array)
            to = QualifiedType::make(
                type_table.pointer_to(type_table[to.unqualified()].operand),
                cv_none);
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
            TokenIndex first = written.token();
            TokenIndex end = first + 1;
            if (!written.is_token()) {
                first = written.first_token();
                end = written.end_token();
            }
            if (end == first + 1 &&
                tokens[first].kind == TokenKind::Identifier) {
                LookupResult x = lookup_unqualified(tokens.identifier(first),
                                                    LookupFilter::Any);
                EntityIndex named = x.entity;
                if (!named)
                    named = x.unknown_entity;
                names_parameter =
                    named && entity_table[named].kind == Entity::Kind::None &&
                    entity_table[named].template_record;
                if (named && entity_table[named].kind == Entity::Kind::None &&
                    entity_table[named].template_record &&
                    !entity_table[named].held_by_template &&
                    entity_table[named].type == to) {
                    out.kind = TemplateArgument::KindT::Value;
                    out.type = to;
                    out.template_entity = named;
                    out.value = entity_table[named].value;
                    return AnalysisResult::WellFormed;
                }
                /* [temp.class.spec.match]/2, [temp.deduct.type]/13: a
                   partial specialization's parameter of another type
                   (template<class T, T N> struct A<Y<T>, N> of a primary's
                   typename T::value_type) is deduced from the argument,
                   its type from the argument's; the deduced arguments are
                   then substituted and matched (substitute_specialization) */
                if (specialized_arguments && names_parameter &&
                    !entity_table[named].held_by_template &&
                    entity_table[named].type.unqualified()) {
                    out.kind = TemplateArgument::KindT::Value;
                    out.type = entity_table[named].type;
                    out.template_entity = named;
                    out.value = entity_table[named].value;
                    return AnalysisResult::WellFormed;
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
            out.kind = TemplateArgument::KindT::Value;
            out.type = to;
            out.template_entity = dependent_value_entity(written);
            out.value = UINT32_MAX;
            return AnalysisResult::WellFormed;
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
    if (type_table[to.unqualified()].kind == Type::Kind::ClassType &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus20)
        return ill_formed(at,
                          "a non-type template-parameter of class type "
                          "requires C++20",
                          "temp.param");
    /* in a template's own declaration, a non-type template-parameter's
       name: a value dependent argument ([temp.dep.constexpr]/2), of a
       parameter of the same type */
    TokenIndex first = written.token();
    TokenIndex end = first + 1;
    if (!written.is_token()) {
        first = written.first_token();
        end = written.end_token();
    }
    if (end == first + 1 && tokens[first].kind == TokenKind::Identifier) {
        LookupResult x =
            lookup_unqualified(tokens.identifier(first), LookupFilter::Any);
        EntityIndex named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (named && entity_table[named].kind == Entity::Kind::None &&
            entity_table[named].template_record &&
            !entity_table[named].held_by_template) {
            if (placeholder_to)
                to = QualifiedType::make(entity_table[named].type.unqualified(),
                                         cv_none);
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
                    Type::Kind::Placeholder &&
                (is_integral(to) ||
                 type_table[to.unqualified()].kind == Type::Kind::Enumeration);
            /* [temp.arg.nontype]/2, [expr.const]/10: an integral
               conversion of a value-dependent name (an int parameter as a
               std::size_t one's argument) is made and checked for
               narrowing with the instantiation's value */
            QualifiedType from = entity_table[named].type;
            /* [conv.prom]/4: an unscoped enumeration's value promotes to an
               integral type, as a converted constant expression may
               ([expr.const]/10): such a parameter (TagT N with TagT an
               enumeration, LLVM's PointerSumType) is as an integral one */
            bool integral_from = is_integral(from);
            if (unscoped_enumeration(from) && is_integral(to) &&
                fundamental_of(to) != FundamentalType::Bool)
                integral_from = true;
            /* (not in a function parameter's type or a specialization's
               arguments, which deduction matches against: [temp.deduct.type]
               /17's types shall not differ there, which it does not
               check) */
            deferred = deferred ||
                       (integral_from && is_integral(to) &&
                        fundamental_of(to) != FundamentalType::Bool &&
                        !parameter_specifiers && !declaring_specializations);
            /* (a class parameter's argument is converted from another
               type, checked below: value-dependent) */
            bool converted =
                type_table[to.unqualified()].kind == Type::Kind::ClassType &&
                !(entity_table[named].type == to);
            /* [temp.deduct.type]/17: in a type deduction matches, a
               parameter whose type differs from the one of the template
               named is the argument as it is (the types are compared by
               the deduction, which fails then); cv-qualifiers of the
               parameter's type are ignored ([temp.param]/6) */
            /* (a partial specialization's: matched with the use's value
               converted, [impl.clang], deduce_type) */
            /* (a parameter's type itself a template parameter, U of
               X<U, Value>: compared by the deduction too) */
            bool matched_elsewhere =
                (type_table[to.unqualified()].kind ==
                     Type::Kind::TemplateParameter &&
                 type_table[from.unqualified()].kind ==
                     Type::Kind::TemplateParameter) ||
                (is_integral(to) &&
                 (type_table[from.unqualified()].kind ==
                      Type::Kind::TemplateParameter ||
                  ((parameter_specifiers || declaring_specializations) &&
                   integral_from)));
            /* [temp.arg.nontype]/2: a reference parameter binds neither a
               reference parameter's const object, unless it is to const,
               nor a non-reference parameter's value */
            const struct Type &bound = type_table[from.unqualified()];
            const struct Type &binding = type_table[to.unqualified()];
            if (binding.kind == Type::Kind::LvalueReference &&
                ((bound.kind == Type::Kind::LvalueReference &&
                  bound.operand.unqualified() ==
                      binding.operand.unqualified() &&
                  bound.operand.cv().without(binding.operand.cv())) ||
                 from.unqualified() == binding.operand.unqualified()))
                return ill_formed(at,
                                  "a reference non-type parameter does not "
                                  "bind this parameter",
                                  "temp.arg.nontype");
            /* [temp.arg.nontype]/2: a reference parameter binds an object
               of a less qualified reference parameter (a partial
               specialization's, [impl.clang]) */
            if ((parameter_specifiers || declaring_specializations) &&
                binding.kind == Type::Kind::LvalueReference &&
                bound.kind == Type::Kind::LvalueReference &&
                bound.operand.unqualified() == binding.operand.unqualified())
                matched_elsewhere = true;
            /* (in a partial specialization's arguments, a parameter of a
               dependent type, X<T> with X an alias template the
               instantiation bound: [temp.deduct.type]/17 compares it, as a
               template parameter's) */
            if (declaring_specializations && is_integral(to) &&
                type_table[from.unqualified()].kind == Type::Kind::Dependent)
                matched_elsewhere = true;
            /* [temp.class.spec]/8.2: "The specialization shall
               be more specialized than the primary template": a parameter
               of a type that is no template parameter as the argument of
               one whose type is the specialization's own type parameter
               (template<class U, U V> struct F; template<class W, int V>
               struct F<W, V>): deducing the primary's from it fails
               ([impl.clang], in an instantiation) */
            if (declaring_specializations &&
                type_table[to.unqualified()].kind ==
                    Type::Kind::TemplateParameter &&
                !depends_on_template_parameter(from))
                return ill_formed(at,
                                  "a class template partial specialization "
                                  "shall be more specialized than the primary "
                                  "template",
                                  "temp.class.spec");
            if (matched_elsewhere)
                deferred = true;
            /* ([temp.arg.nontype]/2: a parameter of a dependent type, a
               template template-parameter's T<A, B> with template<class U,
               U> class T, takes the argument converted once an
               instantiation gives the type) */
            bool dependent_parameter_type = !declaring_specializations &&
                                            !converted &&
                                            depends_on_template_parameter(to);
            if (dependent_parameter_type)
                deferred = true;
            if (!deferred && !converted && !(entity_table[named].type == to))
                return not_supported_because(
                    at, "temp.arg.nontype",
                    "a non-type parameter used as an argument of another type");
            if (!converted) {
                out.kind = TemplateArgument::KindT::Value;
                out.type = to;
                /* (what the deduction compares with the argument's type) */
                /* (an unscoped enumeration's: the integral parameter's
                   type it promotes to) */
                if (matched_elsewhere &&
                    (is_integral(from) || type_table[from.unqualified()].kind ==
                                              Type::Kind::TemplateParameter))
                    out.type = entity_table[named].type;
                /* (a less qualified reference is matched by its own
                   type) */
                if (matched_elsewhere &&
                    binding.kind == Type::Kind::LvalueReference)
                    out.type = from;
                /* (the argument's own type, which deduction compares with
                   the deduced parameter's, [temp.deduct.type]/17) */
                if (dependent_parameter_type && !matched_elsewhere)
                    out.type = entity_table[named].type;
                out.template_entity = named;
                out.value = entity_table[named].value;
                return AnalysisResult::WellFormed;
            }
        }
        /* an alias template's parameter bound to a value-dependent
           argument (enable_if_t<is_integral<T>::value, int>): that
           argument */
        if (named && entity_table[named].kind == Entity::Kind::DependentValue) {
            out.kind = TemplateArgument::KindT::Value;
            out.type = to;
            out.template_entity = named;
            out.value = UINT32_MAX;
            return AnalysisResult::WellFormed;
        }
        /* in an instantiation, a pointer, reference or std::nullptr_t
           parameter's name (bind_template_argument): its argument */
        if (named && entity_table[named].kind == Entity::Kind::None &&
            !entity_table[named].instantiation &&
            !entity_table[named].template_record &&
            entity_table[named].defined &&
            (placeholder_to || entity_table[named].type == to)) {
            if (placeholder_to)
                to = QualifiedType::make(entity_table[named].type.unqualified(),
                                         cv_none);
            out.kind = TemplateArgument::KindT::Value;
            out.type = to;
            out.value = entity_table[named].value;
            return AnalysisResult::WellFormed;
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
        for (TokenIndex t = first; t < end; t++) {
            if (is_operator(tokens[t], PreprocessingOpOrPunc::ColonColon))
                qualified = true;
            if (is_operator(tokens[t], PreprocessingOpOrPunc::Ellipsis) ||
                (t + 1 < end && tokens[t].kind == TokenKind::Identifier &&
                 is_operator(tokens[t + 1],
                             PreprocessingOpOrPunc::LeftParenthesis)))
                other = true;
        }
        for (TokenIndex t = first; qualified && !other && t < end; t++) {
            if (tokens[t].kind != TokenKind::Identifier ||
                !dependent_entity_named(t, first))
                continue;
            out.kind = TemplateArgument::KindT::Value;
            out.type = to;
            out.template_entity = dependent_value_entity(written);
            out.value = UINT32_MAX;
            return AnalysisResult::WellFormed;
        }
    }
    if (placeholder_to) {
        /* [temp.arg.nontype]/1: deduce the placeholder parameter type
           from the template argument expression */
        ExpressionMeaning m;
        VTRY(r, expression(written, m));
        QualifiedType deduced = m.type;
        bool decltype_auto = false;
        contains_placeholder(entity_table[p].type, decltype_auto);
        const struct Type &mr = type_table[deduced.unqualified()];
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
            deduced = QualifiedType::make(deduced.unqualified(), cv_none);
        } else if (mr.kind == Type::Kind::Function ||
                   mr.kind == Type::Kind::Array)
            deduced = decayed(deduced);
        else
            deduced = QualifiedType::make(deduced.unqualified(), cv_none);
        /* [dcl.type.auto.deduct]/5: decltype(auto)'s type is the
           argument's decltype ([dcl.type.decltype]/1): a reference for a
           parenthesized lvalue or an xvalue ((y) deduces Y&) */
        bool by_decltype = false;
        EntityIndex decltype_constraint = {};
        contains_placeholder(entity_table[p].type, by_decltype,
                             decltype_constraint);
        QualifiedType declared_type;
        if (by_decltype &&
            decltype_of(m, names_entity(written), declared_type)) {
            Type::Kind dk = type_table[declared_type.unqualified()].kind;
            if (dk == Type::Kind::LvalueReference ||
                dk == Type::Kind::RvalueReference)
                deduced = declared_type;
        }
        /* [temp.param]/6: a non-type parameter is not of type void */
        if (type_table[deduced.unqualified()].kind == Type::Kind::Fundamental &&
            type_table[deduced.unqualified()].fundamental ==
                FundamentalType::Void)
            return ill_formed(at,
                              "a template parameter deduced to the type void",
                              "temp.param");
        /* [temp.arg.nontype]/1, [dcl.type.class.deduct]/1: a parameter
           of a deduced class type (template <StringLiteral N>) takes the
           class class template argument deduction gives for the argument
           as an initializer (V8's ComponentWithZone<kGraphZoneName>) */
        if (EntityIndex named_template =
                placeholder_class_template(entity_table[p].type)) {
            EntityIndex deduced_c{};
            TemplateRef deducing = class_template_for_deduction(named_template);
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
        EntityIndex constrained_by = 0;
        contains_placeholder(entity_table[p].type, none_value, constrained_by);
        if (constrained_by && !depends_on_template_parameter(deduced)) {
            VTRY(constraint_result,
                 placeholder_constraint(at, constrained_by, deduced));
        }
        if (EntityIndex named =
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
         type_table[to.unqualified()].kind == Type::Kind::Enumeration) &&
        alias_argument_kept(written)) {
        out.kind = TemplateArgument::KindT::Value;
        out.type = to;
        out.template_entity = dependent_value_entity(written);
        out.value = UINT32_MAX;
        return AnalysisResult::WellFormed;
    }
    /* [temp.dep.constexpr]/2: another expression naming a template
       parameter (is_integral<T>::value): value-dependent, not analysed
       until an instantiation gives the parameters values */
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        if (!dependent_entity_named(t, first))
            continue;
        /* (a parameter's type that depends on another parameter,
           SameType<void (U::*)(unsigned), &U::setHash>: the argument is
           checked against it once an instantiation gives both,
           [temp.arg.nontype]/2) */
        if (!is_integral(to) &&
            type_table[to.unqualified()].kind != Type::Kind::Enumeration &&
            type_table[to.unqualified()].kind != Type::Kind::ClassType &&
            !depends_on_template_parameter(to))
            return not_supported_because(
                at, "temp.dep.constexpr",
                "a dependent argument for a non-integral, non-enumeration "
                "parameter");
        out.kind = TemplateArgument::KindT::Value;
        out.type = to;
        out.template_entity = dependent_value_entity(written);
        out.value = UINT32_MAX;
        return AnalysisResult::WellFormed;
    }
    /* [temp.arg.nontype]/2: an argument for a parameter whose type is
       dependent (X<A> of template<class A, A B = &n>) is converted to it
       once an instantiation gives the type: kept, as a value-dependent
       one is */
    if (!specialized_arguments && depends_on_template_parameter(to)) {
        out.kind = TemplateArgument::KindT::Value;
        out.type = to;
        out.template_entity = dependent_value_entity(written);
        out.value = UINT32_MAX;
        return AnalysisResult::WellFormed;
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
    if (type_table[to.unqualified()].kind == Type::Kind::ClassType)
        return class_argument(at, to, written, out);
    if (type_table[to.unqualified()].kind == Type::Kind::PointerToMember)
        return member_pointer_argument(at, to, written, out);
    const struct Type &tr = type_table[to.unqualified()];
    if (tr.kind == Type::Kind::Fundamental &&
        tr.fundamental == FundamentalType::StdNullptrT) {
        /* [temp.arg.nontype]/2: a converted constant expression of the
           type; every one has the null pointer value ([basic.fundamental]).
           A null pointer constant of another type is not followed */
        if (!written.is_token() ||
            this->syntax_parser.keyword_of(tokens[written.token()]) !=
                StandardKeyword::Nullptr) {
            ExpressionMeaning null;
            VTRY(er, expression(written, null));
            VTRY_SET(er, operand_value(at, null));
            if (fundamental_of(null.type) != FundamentalType::StdNullptrT &&
                !depends_on_template_parameter(null.type))
                /* [temp.arg.nontype]/2: no conversion to std::nullptr_t
                   but a null pointer constant of that type (clang: "must
                   be cast", "cannot be converted") */
                return ill_formed(at,
                                  "a std::nullptr_t template argument shall "
                                  "be of that type",
                                  "temp.arg.nontype");
            if (fundamental_of(null.type) != FundamentalType::StdNullptrT)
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
        out.kind = TemplateArgument::KindT::Value;
        out.type = to;
        return AnalysisResult::WellFormed;
    }
    /* the kind read before the expression's analysis, which may add types
       (and move the table tr is in) */
    Type::Kind to_kind = tr.kind;
    ExpressionMeaning m;
    AnalysisResult r = expression(written, m);
    /* [temp.arg.nontype]/2, [expr.const]/10: a converted constant
       expression, whose conversion sequence may be user-defined: a
       conversion function to the parameter's type (V8's
       MaybeRepVector<MaybeRegisterRepresentation::Word32()> of an Enum
       parameter, through constexpr operator Enum()) */
    if (r == AnalysisResult::WellFormed &&
        type_table[m.type.unqualified()].kind == Type::Kind::ClassType &&
        (to_kind == Type::Kind::Enumeration || is_integral(to))) {
        VTRY(conversion,
             conversion_function_call(
                 at, m, QualifiedType::make(to.unqualified(), cv_none), false)
                 .result());
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    VTRY_SET(r, operand_value(at, m));
    if (to_kind == Type::Kind::Enumeration) {
        /* [expr.const]/10's converted constant expression of an
           enumeration type: one of that type (no conversion) */
        Type::Kind from_kind = type_table[m.type.unqualified()].kind;
        /* no standard conversion gives an enumeration from an integer or
           from another enumeration ([conv.integral]/1): no converted
           constant expression, a substitution failure in deduction */
        if (r == AnalysisResult::WellFormed &&
            m.type.unqualified() != to.unqualified() &&
            (from_kind == Type::Kind::Fundamental ||
             from_kind == Type::Kind::Enumeration))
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
        out.kind = TemplateArgument::KindT::Value;
        out.type = to;
        out.value = m.value;
        return AnalysisResult::WellFormed;
    }
    /* [temp.class.spec]/8.2: "The type of a template parameter
       corresponding to a specialized non-type argument shall not be
       dependent on a parameter of the specialization" (C<T, 1> of
       template<class T, T t> struct C) */
    if (specialized_arguments &&
        type_table[to.unqualified()].kind == Type::Kind::TemplateParameter)
        return ill_formed(at,
                          "the type of the template parameter of a specialized "
                          "non-type argument depends on a parameter of the "
                          "specialization",
                          "temp.class.spec");
    if (!is_integral(to)) {
        const char *what = "parameter is of a type that is not integral";
        switch (type_table[to.unqualified()].kind) {
        case Type::Kind::PointerToMember:
            what = "parameter is a pointer to member";
            break;
        case Type::Kind::LvalueReference:
        case Type::Kind::RvalueReference:
            what = "parameter is a reference";
            break;
        case Type::Kind::Pointer:
            what = "parameter is a pointer";
            break;
        case Type::Kind::Fundamental:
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
        if (!en.scoped && en.promoted != FundamentalType::None)
            m.type = QualifiedType::make(type_table.fundamental(en.promoted),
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
    /* [temp.arg.nontype]/2: a converted constant expression of the
       parameter's integral type ([expr.const]/10), which no conversion
       from a pointer is (C++03 [temp.arg.nontype]/5: integral promotions
       and conversions only) */
    if (type_table[m.type.unqualified()].kind == Type::Kind::Pointer)
        return ill_formed(at,
                          "a non-type template argument of pointer type for "
                          "a parameter of integral type",
                          "temp.arg.nontype");
    /* [expr.const]/10: no floating-integral conversion in a converted
       constant expression (clang: "conversion from 'double' to 'unsigned
       char' is not allowed") */
    if (is_floating(m.type))
        return ill_formed(at,
                          "a floating-point value is no converted constant "
                          "expression of an integral type",
                          "temp.arg.nontype");
    if (!is_integral(m.type)) {
        const char *what = "argument is of a type that is not integral";
        switch (type_table[m.type.unqualified()].kind) {
        case Type::Kind::ClassType:
            what = "argument is of class type";
            break;
        case Type::Kind::Pointer:
            what = "argument is a pointer";
            break;
        case Type::Kind::Fundamental:
            what = "argument is of floating-point type";
            break;
        case Type::Kind::Dependent:
            what = "argument is of a dependent type";
            break;
        case Type::Kind::Enumeration:
            what = "argument is of enumeration type";
            break;
        default:
            break;
        }
        return not_supported_because(at, "temp.arg.nontype", what);
    }
    bool constant = false;
    r = integral_constant_expression(at, m, constant);
    if (r != AnalysisResult::WellFormed)
        return r;
    if (constant)
        VTRY_SET(r, converted_constant_expression(at, m, fundamental_of(to),
                                                  constant));
    /* [temp.arg.nontype]/2: a converted constant expression; one known
       not to be constant (a call of a function that is not constexpr) */
    if (!constant && r == AnalysisResult::WellFormed &&
        m.evaluation == Constness::NotConstant)
        return ill_formed(at,
                          "the template argument of a non-type template "
                          "parameter of integral type shall be a converted "
                          "constant expression",
                          "temp.arg.nontype");
    /* (one a rule of [expr.const] makes not constant) */
    if (!constant && r == AnalysisResult::WellFormed && constant_stop == 3)
        return not_a_constant_expression(at);
    if (!constant)
        return not_supported_because(at, "temp.arg.nontype",
                                     "argument is not constant");
    out.kind = TemplateArgument::KindT::Value;
    out.type = to;
    out.value = m.value;
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::address_argument(SyntaxRef at,
                                                  QualifiedType to,
                                                  SyntaxElement written,
                                                  TemplateArgument &out)
{
    const struct Type r = type_table[to.unqualified()];
    bool reference = r.kind == Type::Kind::LvalueReference;
    out.kind = TemplateArgument::KindT::Value;
    out.type = to;
    if (!reference && written.is_token() &&
        written.keyword() == StandardKeyword::Nullptr)
        return AnalysisResult::WellFormed;
    /* [expr.prim.paren]/1: (&x) is what &x is; before C++11 the
       argument is an id-expression ([ext:clang_later_edition_features]:
       clang's -Wc++11-extensions, once) */
    SyntaxElement unparenthesized = written;
    while (unparenthesized.is(SyntaxKind::PrimaryExpression) &&
           unparenthesized.size() == 3 &&
           first_element(unparenthesized.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis))
        unparenthesized = first_element(unparenthesized.elements(1));
    if (unparenthesized != written) {
        if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            !instantiation_depth) {
            AnalysisResult extension = recoverable_extension_used(
                DiagnosticId::SemaCxx11Extension, written.first_token(),
                "parentheses around address non-type template arguments");
            if (extension != AnalysisResult::WellFormed)
                return extension;
        }
        return address_argument(at, to, unparenthesized, out);
    }
    SyntaxElement operand = written;
    bool address_of = false;
    UnaryOperationPrefix taken = written.unary_operation().prefix();
    if (taken && taken.op().is(PreprocessingOpOrPunc::Ampersand)) {
        operand = taken.operand();
        address_of = true;
    }
    if (reference && address_of)
        return ill_formed(
            at, "the address-of operator for a reference parameter's argument",
            "temp.arg.nontype");
    /* [over.over]/1: "a non-type template parameter": an overload set's
       name is the function the parameter's type selects */
    FunctionSet set;
    /* (a function template-id too: the parameter's type deduces what
       its arguments leave, [temp.deduct.funcaddr]) */
    bool selected =
        named_function_set(operand, set) ||
        operand.is(SyntaxKind::SimpleTemplateId, SyntaxKind::TemplateId);
    ExpressionMeaning m;
    AnalysisResult result{};
    if (selected)
        result = target_expression(operand, to, m);
    else
        result = expression(operand, m);
    if (result != AnalysisResult::WellFormed)
        return result;
    EntityIndex e = m.entity;
    if (!e && !reference && written.is(SyntaxKind::CastExpression)) {
        /* [conv.ptr]/1, [expr.static.cast]: (T)nullptr of the parameter's
           type is its null pointer value */
        SyntaxElement last = last_element(written.elements());
        if (last.is_token() && last.keyword() == StandardKeyword::Nullptr &&
            m.type.unqualified() == to.unqualified())
            return AnalysisResult::WellFormed;
        /* [temp.arg.nontype]/5 (C++11, C++14): a cast null pointer constant
           of the parameter's type is its null pointer value; of another
           pointer type it does not match (clang's "null non-type template
           argument of type ... does not match") */
        const Type::Kind given_kind = type_table[m.type.unqualified()].kind;
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
            tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            (given_kind == Type::Kind::Pointer ||
             given_kind == Type::Kind::PointerToMember) &&
            r.kind == Type::Kind::Pointer && !contains_placeholder(to) &&
            !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type) &&
            (given_kind == Type::Kind::PointerToMember ||
             (m.evaluation == Constness::Constant && m.value != 0))) {
            /* (a cast integer is no address of an object: "is invalid") */
            if (given_kind == Type::Kind::Pointer)
                return ill_formed(at,
                                  "a non-null pointer made from an integer as "
                                  "a template argument",
                                  "temp.arg.nontype");
            return ill_formed(at,
                              "a null member pointer argument of a pointer "
                              "parameter",
                              "temp.arg.nontype");
        }
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
            tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            given_kind == Type::Kind::Pointer &&
            r.kind == Type::Kind::Pointer &&
            m.evaluation == Constness::Constant && m.value == 0 &&
            !contains_placeholder(to) && !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type)) {
            if (m.type.unqualified() == to.unqualified())
                return AnalysisResult::WellFormed;
            return ill_formed(at,
                              "a null pointer argument of another type than "
                              "the parameter's",
                              "temp.arg.nontype");
        }
    }
    if (!e) {
        /* [temp.arg.nontype]/2: the pointer or reference value shall not
           be or refer to "a string literal object" or a subobject of one
           ("Knope" + 1), nor "a temporary object" (a reference
           parameter's prvalue argument) */
        TokenIndex first = operand.token();
        if (!operand.is_token())
            first = operand.first_token();
        if (tokens[first].literal == LiteralKind::StringLiteral)
            return ill_formed(at,
                              "a string literal object, or a subobject of "
                              "one, as the argument of a pointer or "
                              "reference parameter",
                              "temp.arg.nontype");
        if (reference && m.category == ValueCategory::Prvalue)
            return ill_formed(at,
                              "a temporary object as the argument of a "
                              "reference parameter",
                              "temp.arg.nontype");
        /* [conv.ptr]/1: an integer or floating value that names nothing
           has no conversion to a pointer in a converted constant
           expression ([expr.const]/10): a null pointer is written as the
           literal or a cast of the parameter's type */
        const struct Type &given = type_table[m.type.unqualified()];
        bool arithmetic = given.kind == Type::Kind::Enumeration;
        if (given.kind == Type::Kind::Fundamental)
            arithmetic = given.fundamental != FundamentalType::StdNullptrT &&
                         given.fundamental != FundamentalType::Void;
        if (r.kind == Type::Kind::Pointer && arithmetic &&
            m.category == ValueCategory::Prvalue && !contains_placeholder(to) &&
            !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type))
            return ill_formed(at,
                              "an arithmetic value as the argument of a "
                              "pointer parameter",
                              "temp.arg.nontype");
        /* C++03 [temp.arg.nontype]/1: before C++11 the argument of a
           pointer or reference parameter is an id-expression (with & for
           a pointer) naming an object or function: a string literal, a
           subobject or a member of an anonymous union names none (clang's
           "non-type template argument does not refer to any declaration") */
        /* (a parenthesized one is clang's extension before C++11, its
           entity not followed here; from C++11 a null pointer value is
           an argument too, also not followed here) */
        bool parenthesized = !written.is_token() && written.size() &&
                             first_element(written.elements())
                                 .is(PreprocessingOpOrPunc::LeftParenthesis) &&
                             !written.is(SyntaxKind::CastExpression);
        if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            !parenthesized && !contains_placeholder(to) &&
            !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type))
            return ill_formed(at,
                              "the argument of a pointer or reference "
                              "parameter shall name an object or function",
                              "temp.arg.nontype");
        /* [temp.arg.nontype]/2 (C++11, C++14): a reference parameter's
           argument names an object or function with linkage: a subobject
           or bit-field is none (clang's "does not refer to any
           declaration") */
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
            (r.kind == Type::Kind::LvalueReference ||
             r.kind == Type::Kind::RvalueReference) &&
            m.category != ValueCategory::Prvalue && !contains_placeholder(to) &&
            !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type))
            return ill_formed(at,
                              "the argument of a reference parameter shall "
                              "name an object or function",
                              "temp.arg.nontype");
        return not_supported_because(
            at, "temp.arg.nontype",
            "an address argument that does not name an entity");
    }
    const Entity x = entity_table[e];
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
        entity_table[x.enclosing].kind == Entity::Kind::ClassType)
        static_member = !x.nonstatic_member;
    /* [temp.arg.nontype]/2 (C++17): an object of static storage duration
       declared in a block (V8's static constexpr char replacement[] in a
       function, the argument of CopyEscapedRaw<replacement>) */
    bool local_static =
        x.kind == Entity::Kind::Variable && !x.automatic &&
        !x.cxx_thread_local && x.enclosing && !is_namespace(x.enclosing) &&
        entity_table[x.enclosing].kind != Entity::Kind::ClassType;
    /* [impl.clang] (of a function that is no specialization and not
       inline, whose local the argument's specialization keeps to this
       translation unit, as clang does; a specialization's or an inline
       function's local
       needs the function emitted with it: not analysed) */
    if (local_static) {
        EntityIndex owner = enclosing_function(entity_table, e);
        local_static =
            owner && !entity_table[owner].instantiation &&
            (!entity_table[owner].inline_ ||
             entity_table[owner].linkage_of_name == Entity::Linkage::Internal);
    }
    /* [temp.inst]/4: the address names the member function of a class
       template specialization whose definition is not instantiated yet:
       the argument odr-uses it ([basic.def.odr]/5), so it is instantiated
       with the translation unit's other needed members */
    if (static_member && x.kind == Entity::Kind::Function && !unevaluated)
        mark_needed(e);
    /* [temp.arg.nontype]/2: an object of thread storage duration has no
       address that is the same in each thread: clang's "refers to
       thread-local object" */
    if (x.kind == Entity::Kind::Variable && x.c11_thread_local)
        return ill_formed(at,
                          "a non-type template argument shall not refer to a "
                          "thread-local object",
                          "temp.arg.nontype");
    if ((x.kind != Entity::Kind::Variable &&
         x.kind != Entity::Kind::Function) ||
        (x.instantiation && x.kind != Entity::Kind::Function) ||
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
    /* [temp.arg.nontype]/1 (C++14): the object or function an address
       argument names has linkage, which C++17 dropped (a deduction failure
       in a substitution) */
    if (tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
        entity_without_linkage(e))
        return ill_formed(at,
                          "a non-type template argument refers to an object "
                          "or function with linkage",
                          "temp.arg.nontype");
    /* [expr.const]/10: a converted constant expression allows
       qualification and function pointer conversions, and a reference
       binding directly: the type referred to is reference-compatible
       ([dcl.init.ref]/4) with the object's, an array's element's for a
       pointer it decays to */
    /* clang's "builtin functions must be directly called" [impl.clang] */
    if (x.kind == Entity::Kind::Function && operand.is_token() &&
        operand.is_identifier() &&
        builtin_spelled(tokens.identifier(operand.token())))
        return not_supported_because(at, "temp.arg.nontype",
                                     "the address of a builtin function");
    /* (C++03 [temp.arg.nontype]/5 allows the qualification conversion
       and the array-to-pointer conversion too) */
    bool converting = true;
    const struct Type xr = type_table[x.type.unqualified()];
    /* [temp.arg.nontype]/1 (C++14): an argument for a pointer parameter is
       "expressed as & id-expression", the & omitted only for an array or a
       function: a pointer object named for its value is none (C++17
       allows any converted constant expression) */
    if (!reference && !address_of && r.kind == Type::Kind::Pointer &&
        xr.kind == Type::Kind::Pointer &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus17) {
        TokenIndex where = at.first_token();
        if (written.is_token())
            where = written.token();
        return ill_formed_at_token(
            where,
            "a non-type template argument for a template "
            "parameter of pointer type must have its address "
            "taken",
            "temp.arg.nontype");
    }
    auto fits = [&](QualifiedType wanted, QualifiedType given) {
        if (wanted == given)
            return true;
        return converting && reference_compatible(wanted, given);
    };
    bool same = false;
    if (reference || address_of)
        same = xr.kind != Type::Kind::LvalueReference &&
               xr.kind != Type::Kind::RvalueReference &&
               fits(r.operand, x.type);
    else if (xr.kind == Type::Kind::Array)
        same = fits(r.operand, xr.operand);
    else if (xr.kind == Type::Kind::Function)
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
            no_conversion = xr.kind != Type::Kind::LvalueReference &&
                            xr.kind != Type::Kind::RvalueReference;
        else if (xr.kind == Type::Kind::Array ||
                 xr.kind == Type::Kind::Function)
            no_conversion = true;
        else if (xr.kind == Type::Kind::Enumeration)
            no_conversion = true;
        else if (xr.kind == Type::Kind::Fundamental)
            no_conversion = xr.fundamental != FundamentalType::StdNullptrT;
        bool placeholder = false;
        contains_placeholder(to, placeholder);
        if (converting && no_conversion && !selected && !placeholder &&
            (reference || r.kind == Type::Kind::Pointer) &&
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
    return AnalysisResult::WellFormed;
}

/*
 * [temp.arg.nontype]/2: a pointer to member parameter's argument, a
 * converted constant expression of the parameter's type ([expr.const]/10):
 * nullptr, or &C::m of exactly that type naming one non-static data member
 * or one function.  The value is the member's entity (0 for a null
 * member pointer); its uses have no rules yet, as an address's.
 */
AnalysisResult SemanticAnalysis::member_pointer_argument(SyntaxRef at,
                                                         QualifiedType to,
                                                         SyntaxElement written,
                                                         TemplateArgument &out)
{
    out.kind = TemplateArgument::KindT::Value;
    out.type = to;
    if (written.is_token() && written.keyword() == StandardKeyword::Nullptr)
        return AnalysisResult::WellFormed;
    /* [expr.prim.paren]/1: (&C::m) is what &C::m is; before C++11
       [ext:clang_later_edition_features] clang's -Wc++11-extensions, as
       address_argument's */
    SyntaxElement unparenthesized = written;
    while (unparenthesized.is(SyntaxKind::PrimaryExpression) &&
           unparenthesized.size() == 3 &&
           first_element(unparenthesized.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis))
        unparenthesized = first_element(unparenthesized.elements(1));
    UnaryOperationPrefix inner = unparenthesized.unary_operation().prefix();
    if (unparenthesized != written && inner &&
        inner.op().is(PreprocessingOpOrPunc::Ampersand)) {
        if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
            !instantiation_depth) {
            AnalysisResult extension = recoverable_extension_used(
                DiagnosticId::SemaCxx11Extension, written.first_token(),
                "parentheses around address non-type template arguments");
            if (extension != AnalysisResult::WellFormed)
                return extension;
        }
        return member_pointer_argument(at, to, unparenthesized, out);
    }
    ExpressionMeaning m;
    VTRY(r, target_expression(written, to, m));
    /* [expr.const]/10: the name of a constexpr variable that was
       initialized with &C::m has that value: its initializer's node */
    SemanticIndex value_node = m.node;
    UnaryOperationPrefix prefixed = written.unary_operation().prefix();
    bool written_address =
        prefixed && prefixed.op().is(PreprocessingOpOrPunc::Ampersand);
    if (!written_address && m.entity &&
        entity_table[m.entity].kind == Entity::Kind::Variable &&
        entity_table[m.entity].constexpr_ &&
        entity_table[m.entity].definition) {
        value_node = entity_table[m.entity].definition;
        bool null = false;
        while (value_node &&
               semantics[value_node].kind == SemanticNode::Kind::Conversion) {
            null = null || semantics[value_node].conversion() ==
                               ConversionKind::NullMemberPointer;
            value_node = semantics[value_node]
                             .as<SemanticNode::Kind::Conversion>()
                             .operand();
        }
        /* (a null member pointer value, as nullptr) */
        if (null && m.type.unqualified() == to.unqualified())
            return AnalysisResult::WellFormed;
        written_address = value_node && semantics[value_node].kind ==
                                            SemanticNode::Kind::MemberPointer;
        /* C++14 [temp.arg.nontype]/1: the argument is "a pointer to
           member expressed as described in 5.3.1" or a constant
           expression evaluating to a null member pointer value: not a
           variable's &C::m before C++17 ([impl.clang] "not a pointer to
           member constant") */
        if (written_address &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus17)
            return ill_formed(at,
                              "the argument of a pointer to member parameter "
                              "shall be a pointer to member written as &C::m",
                              "temp.arg.nontype");
    }
    /* C++03 [temp.arg.nontype]/1: before C++11 the argument is "a pointer
       to member expressed as described in 5.3.1", &C::m (a parenthesized
       one, clang's extension, not followed) */
    bool parenthesized = !written.is_token() && written.size() &&
                         first_element(written.elements())
                             .is(PreprocessingOpOrPunc::LeftParenthesis) &&
                         !written.is(SyntaxKind::CastExpression);
    if (!written_address &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
        !parenthesized && !contains_placeholder(to) &&
        !depends_on_template_parameter(to) &&
        !depends_on_template_parameter(m.type))
        return ill_formed(at,
                          "the argument of a pointer to member parameter "
                          "shall be a pointer to member written as &C::m",
                          "temp.arg.nontype");
    if (!written_address)
        return not_supported_because(at, "temp.arg.nontype",
                                     "pointer to member argument is not &C::m "
                                     "or nullptr");
    if (!(m.type.unqualified() == to.unqualified())) {
        /* (before C++17 no conversion changes a member function's type:
           noexcept is no part of it) */
        const struct Type &given = type_table[m.type.unqualified()];
        bool function_member =
            tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
            given.kind == Type::Kind::PointerToMember &&
            type_table[given.operand.unqualified()].kind ==
                Type::Kind::Function;
        /* [temp.arg.nontype]: a pointer to data member takes a
           qualification conversion only */
        bool data_member = given.kind == Type::Kind::PointerToMember &&
                           type_table[given.operand.unqualified()].kind !=
                               Type::Kind::Function &&
                           !qualification_convertible(m.type, to);
        if ((substituting || function_member || data_member) &&
            !contains_placeholder(to) && !depends_on_template_parameter(to) &&
            !depends_on_template_parameter(m.type))
            return ill_formed(at,
                              "the argument's type does not convert to the "
                              "parameter's type",
                              "temp.arg.nontype");
        /* (a qualification conversion of a pointer to data member, int
           Y::* to const int Y::*: the member is the value) */
        bool qualified_data_member =
            given.kind == Type::Kind::PointerToMember &&
            type_table[given.operand.unqualified()].kind !=
                Type::Kind::Function &&
            qualification_convertible(m.type, to);
        if (!qualified_data_member)
            return not_supported_because(at, "temp.arg.nontype",
                                         "pointer to member argument is of "
                                         "another type than the parameter");
    }
    EntityIndex e = 0;
    if (value_node &&
        semantics[value_node].kind == SemanticNode::Kind::MemberPointer)
        e = semantics[value_node].entity_a();
    if (!e ||
        (entity_table[e].kind != Entity::Kind::Variable &&
         entity_table[e].kind != Entity::Kind::Function) ||
        (entity_table[e].instantiation &&
         entity_table[e].kind != Entity::Kind::Function) ||
        entity_table[e].immediate ||
        (entity_table[e].kind == Entity::Kind::Function &&
         entity_table[e].constexpr_))
        /* (a consteval member function is not recorded: a constexpr one is
           left out; a consteval function's address is no constant expression,
           [expr.const]/13) */
        return not_supported_because(at, "temp.arg.nontype",
                                     "pointer to member argument names no "
                                     "one member that has an address");
    out.value = e.index();
    return AnalysisResult::WellFormed;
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
bool SemanticAnalysis::template_parameters_match(const FunctionTemplate &wanted,
                                                 const FunctionTemplate &given)
{
    if (given.parameter_count == wanted.parameter_count &&
        same_template_parameters(given.first_parameter, wanted.first_parameter,
                                 wanted.parameter_count))
        return true;
    auto same_form = [&](uint32_t i, uint32_t j) {
        const Entity &x =
            entity_table[template_parameter_entities[wanted.first_parameter +
                                                     i]];
        const Entity &y =
            entity_table[template_parameter_entities[given.first_parameter +
                                                     j]];
        if (x.kind != y.kind)
            return false;
        if (x.kind == Entity::Kind::None) {
            /* [temp.arg.template]/3: R's parameter is at least as
               specialized as A's: a plain auto (template<auto n>) accepts
               any type of R's */
            bool plain_auto = false;
            if (type_table[y.type.unqualified()].kind ==
                Type::Kind::Placeholder) {
                bool decltype_auto = false;
                EntityIndex constrained = {};
                contains_placeholder(y.type, decltype_auto, constrained);
                plain_auto = !decltype_auto && !constrained;
            }
            return x.type == y.type || plain_auto;
        }
        if (x.kind == Entity::Kind::TemplateEntity) {
            const FunctionTemplate p = function_templates[x.template_record];
            const FunctionTemplate q = function_templates[y.template_record];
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
        TemplateParameterParts form;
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
AnalysisResult SemanticAnalysis::not_a_template_name(SyntaxRef at)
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
AnalysisResult SemanticAnalysis::template_template_argument(
    SyntaxRef at, EntityIndex parameter, SyntaxElement written,
    TemplateArgument &out, TemplateRef outer, uint32_t position,
    const TemplateArgument *before)
{
    /* the written name: identifier, or nested-name-specifier identifier */
    SyntaxElement name = written;
    SyntaxRef qualifier = 0;
    if (name.is(SyntaxKind::TypeId)) {
        /* (a pack expansion's pattern, TT...: the type-id ends in the
           ellipsis) */
        bool expansion =
            name.size() == 2 &&
            last_element(name.elements()).is(PreprocessingOpOrPunc::Ellipsis);
        if ((name.size() != 1 && !expansion) ||
            !first_element(name.elements()).is(SyntaxKind::TypeSpecifierSeq))
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument that is not a plain type name");
        name = first_element(name.elements());
        if (name.size() != 1)
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument with several type specifiers");
        name = first_element(name.elements());
        if (name.is(SyntaxKind::SimpleTypeSpecifier)) {
            auto c = name;
            /* (a template-id, Trait<void>: a type) */
            SyntaxElement head = first_element(c.elements());
            if (name.size() == 1 && head.is(SyntaxKind::SimpleTemplateId))
                return not_a_template_name(at);
            if (name.size() != 2 || !head.is(SyntaxKind::NestedNameSpecifier))
                return not_supported_because(
                    at, "temp.arg.template",
                    "a template template argument with this type specifier");
            qualifier = head;
            name = last_element(c.elements());
        }
    } else if (name.is(SyntaxKind::QualifiedId)) {
        auto c = name;
        SyntaxElement head = first_element(c.elements());
        if (!head.is(SyntaxKind::NestedNameSpecifier))
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument with an unhandled qualified-id");
        qualifier = head;
        if (name.size() == 2 ||
            (name.size() == 3 &&
             first_element(c.elements(1)).is(StandardKeyword::Template))) {
            name = last_element(c.elements());
        } else {
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument with an unhandled qualified-id");
        }
    }
    /* (a fundamental type's keyword: void) */
    if (name.is_token() && tokens[name.token()].kind == TokenKind::Keyword)
        return not_a_template_name(at);
    if (name.is(SyntaxKind::SimpleTemplateId))
        return not_a_template_name(at);
    if (!name.is_token() || tokens[name.token()].kind != TokenKind::Identifier)
        return not_supported_because(
            at, "temp.arg.template",
            "a template template argument that does not end in an identifier");
    LookupResult x;
    if (qualifier) {
        VTRY_VALUE(scope, nested_name_specifier(qualifier, true));
        /* [temp.dep.type]/9: T::template TT, a member of a dependent type,
           is known only in a specialization: the argument is dependent
           (its written form is analysed again there), and so is the
           template-id ([temp.dep.type]/9.8) */
        if (scope.dependent) {
            out.kind = TemplateArgument::KindT::TemplateName;
            out.type = QualifiedType::make(
                dependent_member_type(scope.dependent,
                                      tokens.identifier(name.token())),
                cv_none);
            return AnalysisResult::WellFormed;
        }
        if (scope.entity && !is_namespace(scope.entity) &&
            entity_table[scope.entity].kind != Entity::Kind::ClassType)
            return not_supported_because(
                at, "temp.arg.template",
                "a template template argument qualified by a non-namespace");
        x = lookup_qualified(scope.entity, tokens.identifier(name.token()),
                             LookupFilter::Any);
    } else {
        x = lookup_unqualified(tokens.identifier(name.token()),
                               LookupFilter::Any);
    }
    EntityIndex named = x.entity;
    if (!named)
        named = x.unknown_entity;
    /* (an injected-class-name names its class template here,
       [temp.local]/1) */
    TemplateRef a = class_template_of(named);
    if (!a)
        a = alias_template_of(named);
    /* [temp.arg.template]/1: a class, enumeration or typedef-name that is
       no template (mlir::TypeID::get<Attribute>(), beside get<Trait>) */
    if (!a && named && !x.unknown && !x.ambiguous &&
        ((entity_table[named].kind == Entity::Kind::ClassType &&
          !entity_table[named].instantiation) ||
         entity_table[named].kind == Entity::Kind::Enumeration ||
         entity_table[named].kind == Entity::Kind::TypedefName))
        return not_a_template_name(at);
    if (!a || function_templates[a].primary)
        return not_supported_because(
            at, "temp.arg.template",
            "a template argument naming no primary class or alias template");
    const FunctionTemplate given = function_templates[a];
    const FunctionTemplate wanted =
        function_templates[entity_table[parameter].template_record];
    bool narrowing = false;
    if (!template_parameters_match(wanted, given) &&
        !template_parameters_accept(wanted, given, outer, position, before,
                                    narrowing)) {
        /* [temp.arg.template]/3, [temp.arg.nontype]/2: a value of P's
           parameter that A's parameter's type does not hold would be a
           narrowing conversion ([dcl.init.list]/7), so A is not at least
           as specialized */
        if (narrowing)
            return ill_formed(at,
                              "a template template argument whose non-type "
                              "parameter's type does not hold the values of "
                              "the template template-parameter's",
                              "temp.arg.template");
        /* [temp.arg.template]/3 (before C++17's P0522R0): the parameter
           lists must match.  [impl.vcc] The matching here does not follow
           every pack and default a valid argument has, so some of those
           are refused with this message (they were refused before too) */
        if (tokens.files.behavior.edition < StandardEdition::Cplusplus17)
            return ill_formed(at,
                              "a template template argument whose template "
                              "parameters this analysis does not find to "
                              "match the template template-parameter's",
                              "temp.arg.template");
        return not_supported_because(
            at, "temp.arg.template",
            "a template template argument whose parameters do not match");
    }
    /* [temp.arg.template]/3: "P is at least as specialized as A": a
       constrained A needs P's constraints to subsume its own
       ([temp.constr.order]); the templates of this analysis compare by
       their atoms (S<Y> with template<D> Y for template<C> P) */
    if (!given.is_parameter && template_head_constrained(given.declaration)) {
        OwnedArray<uint64_t> mine, theirs;
        TemplateRef wanted_ref = entity_table[parameter].template_record;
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
    out.kind = TemplateArgument::KindT::TemplateName;
    if (given.is_parameter) {
        out.template_entity = given.entity;
        out.value = entity_table[given.entity].value;
        return AnalysisResult::WellFormed;
    }
    out.value = given.entity.index();
    return AnalysisResult::WellFormed;
}

/*
 * [temp.arg]/4: "When default template-arguments are used, a template
 * argument list can be empty."  [temp.param]/12: each default
 * template-argument is analysed where the arguments before it name the
 * parameters before it.
 */
AnalysisResult SemanticAnalysis::default_template_arguments(
    SyntaxRef at, TemplateRef template_index,
    OwnedArray<TemplateArgument> &arguments, const OwnedArray<bool> &set)
{
    const FunctionTemplate ft = function_templates[template_index];
    auto parameter_nodes =
        template_parameter_nodes.run(ft.first_parameter, ft.parameter_count);
    auto default_names = template_parameter_default_names.run(
        ft.first_parameter, ft.parameter_count);
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        if (set[i])
            continue;
        SyntaxRef node = parameter_nodes[i];
        TemplateParameterParts form;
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
            for (auto [j, parameter_node] :
                 enumerate(template_parameter_nodes.run(ft.first_parameter,
                                                        ft.parameter_count))) {
                TemplateParameterParts other;
                bool names_it = false;
                SyntaxRef declared = parameter_node;
                /* (the node may start after the type: T ...A) */
                TokenIndex from = declared.first_token();
                while (
                    from > 0 &&
                    !is_operator(tokens[from - 1],
                                 PreprocessingOpOrPunc::Comma) &&
                    !is_operator(tokens[from - 1], PreprocessingOpOrPunc::Less))
                    from--;
                for (TokenIndex k = from; j != i && k < declared.end_token();
                     k++)
                    names_it =
                        names_it ||
                        (own && tokens[k].kind == TokenKind::Identifier &&
                         tokens.identifier(k) == own);
                if (!names_it)
                    continue;
                if (j != i && set[j] &&
                    template_parameter_form(parameter_node, other) &&
                    other.pack && !other.type && !other.template_template &&
                    arguments[j].kind == TemplateArgument::KindT::Pack &&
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
                return AnalysisResult::IllFormed;
            /* (a parameter the function's parameter list names may be
               deduced from a type the deduction here does not follow:
               void () noexcept(B)) */
            uint32_t own_name =
                entity_table[template_parameter_entities[ft.first_parameter +
                                                         i]]
                    .name;
            bool in_function_parameters = false;
            OwnedArray<SyntaxElement> pending;
            for (auto child : ft.declaration.elements())
                pending.append(child);
            while (!pending.empty()) {
                SyntaxElement x = pending.back();
                pending.resize(pending.size() - 1);
                if (x.is_token())
                    continue;
                if (x.is(SyntaxKind::ParametersAndQualifiers)) {
                    for (TokenIndex k = x.first_token(); k < x.end_token(); k++)
                        in_function_parameters =
                            in_function_parameters ||
                            (own_name &&
                             tokens[k].kind == TokenKind::Identifier &&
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
        uint32_t names = default_names[i];
        EntityIndex scope = argument_scope(names, i, arguments.data(),
                                           template_lexical_outer(ft));
        ScopedValue in_scope(current_scope, scope);
        ScopedValue horizon(lookup_horizon, horizon_of(ft.declaration));
        /* ([temp.param]/10: a later redeclaration may have given it,
           after names the first declaration did not see) */
        TokenIndex given = parameter_nodes[i].first_token();
        if (given > lookup_horizon)
            lookup_horizon = given;
        TemplateArgument a;
        AnalysisResult r = template_argument_for(
            at, template_index, i, form.default_argument, arguments.data(), a);
        if (r != AnalysisResult::WellFormed)
            return r;
        arguments[i] = a;
    }
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::type_names_local_class(QualifiedType t) const
{
    const struct Type &record = type_table[t.unqualified()];
    switch (record.kind) {
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration:
        return entity_table[record.entity].kind != Entity::Kind::None &&
               entity_without_linkage(record.entity);
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        return type_names_local_class(record.operand);
    case Type::Kind::Function: {
        CheckedSpan<const QualifiedType> parameters =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < record.parameter_count; i++)
            if (type_names_local_class(parameters[i]))
                return true;
        return type_names_local_class(record.operand);
    }
    case Type::Kind::PointerToMember:
        return type_names_local_class(entity_table[record.entity].type) ||
               type_names_local_class(record.operand);
    default:
        return false;
    }
}

bool SemanticAnalysis::entity_without_linkage(EntityIndex e) const
{
    if (is_local_class(e))
        return true;
    if (!entity_table[e].instantiation)
        return false;
    for (uint32_t i = 0; i < specialization_argument_count(e); i++) {
        const TemplateArgument &a = specialization_template_argument(e, i);
        uint32_t elements = 1;
        if (a.kind == TemplateArgument::KindT::Pack)
            elements = a.count;
        for (uint32_t k = 0; k < elements; k++) {
            uint32_t element = 0;
            if (a.kind == TemplateArgument::KindT::Pack)
                element = k + 1;
            const TemplateArgument &x =
                specialization_template_argument(e, i, element);
            if (x.kind == TemplateArgument::KindT::Type &&
                type_names_local_class(x.type))
                return true;
        }
    }
    return false;
}

} // namespace cplusplus
