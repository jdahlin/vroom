/*
 * alias-template.cpp: [temp.alias] Alias templates: an alias template's
 * declaration and the type a specialization of it designates.
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/*
 * [temp.alias]/1: "A template-declaration in which the declaration is an
 * alias-declaration declares the identifier to be an alias template.  An
 * alias template is a name for a family of types."  One at namespace
 * scope, not declared before: its defining-type-id is analysed with the
 * template-parameters' types, then per template-id (alias_template_type).
 */
AnalysisResult
SemanticAnalysis::alias_template_definition(SyntaxRef n, AliasDeclaration alias,
                                            Access access)
{
    sema::Scope outer = current_scope;
    OwnedArray<SyntaxRef> parameters;
    VTRY(r, template_head_parameters(n, parameters, true, true, false, true));
    uint32_t name = tokens.identifier(alias.identifier().token());
    if (Optional<sema::Declared> prior = outer.bound(name)) {
        /* a redeclaration of the same tokens (libc++'s __swap_result_t in
           two headers), [ext.clang] as clang accepts it; [temp.alias] has no
           rule for one that differs */
        TemplateRef same = alias_template_of(prior);
        /* [basic.scope.declarative]/4: not an alias template at all: a
           different kind of entity (dependent names excepted) */
        if (!same && !entity_table[prior].details().next_overload &&
            entity_table[prior].enclosing == outer &&
            entity_table[prior].kind != Entity::Kind::Function)
            return ill_formed(n,
                              "redefinition of a name as a different kind of "
                              "entity",
                              "basic.scope.declarative");
        if (!same ||
            !same_alias(function_templates[same], parameters, n, alias))
            return not_supported_because(
                n, "temp.alias",
                "a redeclaration of a name as a different alias template");
        entity_table.add_declaration(function_templates[same].entity, n);
        return AnalysisResult::WellFormed;
    }
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, name, index,
                                         scope, first));
    /* [temp.param]/14's rule is a class template's: a default after which
       one is missing is left to clang */
    if (default_missing_after_one(parameters))
        return ill_formed(
            n,
            "if a template-parameter of an alias template has a default "
            "argument, each subsequent template-parameter shall have one",
            "temp.param");
    size_t unsupported_before = unsupported.size();
    r = with_value(current_scope, scope,
                   [&] { return alias_type(alias).result(); });
    /* a type analysis cannot follow with the parameters unbound (T...
       where the template named takes a parameter before its pack,
       typename Q<T>::template X<U> of a dependent Q): it is analysed with
       each use's arguments (alias_template_type), as it is anyway, and
       judged there.  Not where it names a template that has no declaration
       here and a declaration was not parsed: nothing is claimed about it. */
    if (r == AnalysisResult::Unsupported &&
        !(declaration_not_parsed_seen &&
          unsupported.size() > unsupported_before &&
          !strcmp(unsupported[unsupported_before].subclause, "temp.names"))) {
        unsupported.resize(unsupported_before);
        r = AnalysisResult::WellFormed;
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    if (index != function_templates.size()) {
        index = function_templates.size();
        set_template_of_parameters(TemplateRef::at(index), first,
                                   parameters.size());
    }
    FunctionTemplate record =
        new_template(name, outer, n, index, first, parameters.size());
    entity_table[record.entity].defined = true;
    record.definition = alias;
    record.is_alias = true;
    hold_template_name(record, name, outer);
    /* [class.access]/1: a member alias template has the access in force
       where it is declared (its name is found as the held name) */
    entity_table[record.entity].access = access;
    entity_table[record.name].access = access;
    return AnalysisResult::WellFormed;
}

/* whether n redeclares the alias template prior: the same tokens but for
   default arguments the redeclaration leaves out ([temp.param]/14: "The set
   of default template-arguments available for use is obtained by merging
   the default arguments from all prior declarations of the template"; one
   it adds is not followed) */
bool SemanticAnalysis::same_alias(const FunctionTemplate &prior,
                                  const OwnedArray<SyntaxRef> &parameters,
                                  SyntaxRef n, SyntaxRef alias)
{
    if (same_tokens(prior.declaration, n))
        return true;
    OwnedArray<SyntaxRef> before;
    if (template_head_constrained(n) || head_constraint(n) ||
        template_head_constrained(prior.declaration) ||
        head_constraint(prior.declaration) ||
        template_head_parameters(prior.declaration, before, true, true, false,
                                 true) != AnalysisResult::WellFormed ||
        before.size() != parameters.size() ||
        !same_tokens(prior.definition, alias))
        return false;
    for (size_t i = 0; i < before.size(); i++) {
        TemplateParameterParts a, b;
        if (!template_parameter_form(before[i], a) ||
            !template_parameter_form(parameters[i], b) ||
            (b.has_default && !a.has_default))
            return false;
        if (a.has_default == b.has_default) {
            if (!same_tokens(before[i], parameters[i]))
                return false;
            continue;
        }
        /* (the '=' before the default argument is no part of it) */
        const TokenIndex first = before[i].first_token();
        const uint32_t length = first_token(a.default_argument) - 1 - first;
        if (parameters[i].end_token() - parameters[i].first_token() != length)
            return false;
        for (uint32_t t = 0; t < length; t++)
            if (!same_token_spelling(first + t,
                                     parameters[i].first_token() + t))
                return false;
    }
    return true;
}

/*
 * [over.match.class.deduct]/3: "When resolving a placeholder for a deduced
 * class type where the template-name names an alias template A, the
 * guides of A are derived from those of the class template that A names"
 * ([dcl.type.class.deduct]/2).  Only the alias whose defining-type-id is a
 * template-id C<P1, ..., Pn> of a class template with the alias's own
 * template-parameters in order is handled (libc++'s __exception_guard):
 * its guides are C's, the deduced type C's specialization, which is what
 * the alias names for those arguments.
 */
TemplateRef SemanticAnalysis::alias_target(TemplateRef alias,
                                           OwnedArray<SyntaxElement> &written,
                                           bool &identity)
{
    identity = false;
    const FunctionTemplate ft = function_templates[alias];
    SyntaxRef declaration = ft.definition;
    if (!ft.is_alias || !declaration || declaration.size() < 5)
        return 0;
    /* a constrained alias adds its constraints to each guide
       ([over.match.class.deduct]/3.3): not forwarded */
    if (template_head_constrained(ft.declaration) ||
        head_constraint(ft.declaration))
        return 0;
    SyntaxRef id = 0;
    for (SyntaxElement part : declaration.elements())
        if (part.is(SyntaxKind::DefiningTypeId))
            id = part;
    if (!id || id.size() != 1 || first_element(id.elements()).is_token())
        return 0;
    SyntaxRef specifiers = first_element(id.elements());
    if (specifiers.size() != 1 ||
        !first_element(specifiers.elements()).is(SyntaxKind::SimpleTemplateId))
        return 0;
    SyntaxRef target = first_element(specifiers.elements());
    if (target.size() < 3 ||
        first_element(target.elements()).is(SyntaxKind::NestedNameSpecifier))
        return 0;
    OwnedArray<bool> expansion;
    OwnedArray<SyntaxElement> angled;
    between_angles(target, angled);
    for (SyntaxElement part : angled) {
        if (part.is(PreprocessingOpOrPunc::Ellipsis))
            return 0;
        if (part.is(SyntaxKind::TemplateArgumentList)) {
            if (!expansion_list(part, written, expansion))
                return 0;
        } else {
            written.append(part);
            expansion.append(false);
        }
    }
    identity = written.size() == ft.parameter_count;
    for (uint32_t i = 0; i < written.size(); i++) {
        if (expansion[i])
            return 0;
        /* (a pack expansion written inside the argument) */
        for (TokenIndex t = written[i].first_token();
             t < written[i].end_token(); t++)
            if (is_operator(tokens[t], PreprocessingOpOrPunc::Ellipsis))
                return 0;
        if (!identity)
            continue;
        SyntaxElement a = written[i];
        TokenIndex at = a.first_token();
        if (a.end_token() != at + 1 ||
            tokens[at].kind != TokenKind::Identifier ||
            tokens.identifier(at) !=
                entity_table[template_parameter_entities[ft.first_parameter +
                                                         i]]
                    .name)
            identity = false;
    }
    ScopedValue<sema::Scope> declared_in(current_scope,
                                         declaring_scope(ft.entity));
    LookupResult x;
    Optional<sema::Declared> named;
    if (!template_id_name(target, x, named) || x.ambiguous)
        return 0;
    return class_template_of(named);
}

TemplateRef SemanticAnalysis::forwarded_class_template(TemplateRef alias)
{
    OwnedArray<SyntaxElement> written;
    bool identity = false;
    TemplateRef ct = alias_target(alias, written, identity);
    if (!identity)
        return 0;
    return ct;
}

bool SemanticAnalysis::alias_deduced_arguments(
    TemplateRef alias, const OwnedArray<TemplateArgument> &values,
    const OwnedArray<bool> &set, OwnedArray<TemplateArgument> &arguments)
{
    OwnedArray<SyntaxElement> written;
    bool identity = false;
    if (!alias_target(alias, written, identity))
        return false;
    const FunctionTemplate ft = function_templates[alias];
    OwnedArray<bool> given;
    for (uint32_t j = 0; j < ft.parameter_count; j++) {
        arguments.append(TemplateArgument());
        given.append(false);
    }
    for (uint32_t i = 0; i < written.size() && i < set.size(); i++) {
        if (!set[i])
            continue;
        SyntaxElement a = written[i];
        TokenIndex at = a.first_token();
        if (a.end_token() != at + 1 || tokens[at].kind != TokenKind::Identifier)
            continue;
        for (uint32_t j = 0; j < ft.parameter_count; j++)
            if (tokens.identifier(at) ==
                entity_table[template_parameter_entities[ft.first_parameter +
                                                         j]]
                    .name) {
                /* [temp.deduct.type]/9: a parameter deduced twice to
                   different arguments is no deduction */
                if (given[j] && !(arguments[j] == values[i]))
                    return false;
                arguments[j] = values[i];
                given[j] = true;
            }
    }
    for (uint32_t j = 0; j < ft.parameter_count; j++)
        if (!given[j])
            return false;
    return true;
}

AnalysisResult SemanticAnalysis::alias_deduced_class(
    SyntaxRef n, TemplateRef class_template, TemplateRef alias,
    const OwnedArray<TemplateArgument> &values, const OwnedArray<bool> &set,
    Optional<sema::Declared> &c)
{
    c = {};
    OwnedArray<TemplateArgument> arguments;
    if (!alias_deduced_arguments(alias, values, set, arguments))
        return not_supported_because(n, "over.match.class.deduct",
                                     "an alias template whose parameters the "
                                     "deduced class template arguments do not "
                                     "all give");
    TypeIndex type = {};
    VTRY(r, alias_template_specialization(n, alias, arguments, type));
    c = declared_or_none(type_table[type].entity);
    /* [over.match.class.deduct]/3.1: the guide's return type is the class
       template's specialization of the deduced arguments: when they are all
       known, the alias's specialization shall be that class */
    bool complete = true;
    for (bool known : set)
        complete = complete && known;
    if (complete && !dependent_arguments(values)) {
        Optional<sema::Declared> direct;
        VTRY(d, instantiate_class(n, class_template, values.data(),
                                  values.size(), direct));
        if (index_of(direct) != index_of(c)) {
            c = {};
            return not_supported_because(
                n, "over.match.class.deduct",
                "an alias template whose specialization is not the class "
                "the deduction gives");
        }
    }
    return AnalysisResult::WellFormed;
}

TemplateRef SemanticAnalysis::class_template_for_deduction(
    Optional<sema::Declared> e_declared)
{
    Optional<sema::Declared> e = e_declared;
    deduction_through_alias = false;
    deduction_alias = 0;
    TemplateRef ct = class_template_of(e);
    if (ct)
        return ct;
    TemplateRef alias = alias_template_of(e);
    if (!alias)
        return 0;
    ct = forwarded_class_template(alias);
    deduction_through_alias = static_cast<bool>(ct);
    if (!ct) {
        /* [over.match.class.deduct]/3: any alias of a class template's
           specialization: its parameters are deduced from the class's */
        OwnedArray<SyntaxElement> written;
        bool identity = false;
        /* (an alias whose parameters all have defaults names its
           specialization of the defaults where it is no placeholder) */
        const FunctionTemplate ft = function_templates[alias];
        bool needs_argument = false;
        for (const auto &parameter_node : template_parameter_nodes.run(
                 ft.first_parameter, ft.parameter_count)) {
            TemplateParameterParts form;
            if (!template_parameter_form(parameter_node, form) ||
                !form.has_default)
                needs_argument = true;
        }
        if (needs_argument)
            ct = alias_target(alias, written, identity);
        deduction_through_alias = static_cast<bool>(ct);
        if (ct)
            deduction_alias = alias;
    }
    return ct;
}

/*
 * [temp.alias]/2: "When a template-id refers to the specialization of an
 * alias template, it is equivalent to the associated type obtained by
 * substitution of its template-arguments for the template-parameters in
 * the defining-type-id of the alias template."  The defining-type-id
 * analysed again where each template-parameter's name is its argument
 * (a dependent argument's type a template's own, which deduction then
 * sees through).
 */
AnalysisResult SemanticAnalysis::alias_template_type(SyntaxRef id,
                                                     TemplateRef at,
                                                     TypeIndex &type,
                                                     Optional<Qualifiers &> cv)
{
    OwnedArray<TemplateArgument> arguments;
    VTRY(r, template_id_arguments(id, at, arguments));
    return alias_template_specialization(id, at, arguments, type, cv);
}

bool SemanticAnalysis::alias_template_defaulted(SyntaxRef at,
                                                sema::Declared named,
                                                TypeIndex &type,
                                                AnalysisResult &result)
{
    TemplateRef alias = alias_template_of(named);
    if (!alias)
        return false;
    const FunctionTemplate ft = function_templates[alias];
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (const auto &parameter_node :
         template_parameter_nodes.run(ft.first_parameter, ft.parameter_count)) {
        TemplateParameterParts form;
        if (!template_parameter_form(parameter_node, form) ||
            !form.has_default || form.pack)
            return false;
        values.append(TemplateArgument());
        set.append(false);
    }
    result = default_template_arguments(at, alias, values, set);
    if (result != AnalysisResult::WellFormed)
        return true;
    result = alias_template_specialization(at, alias, values, type);
    return true;
}

/* the simple-template-id an alias-declaration's defining-type-id is
   (using A = [ns::] X<args>;), 0 for another type-id */
static SyntaxRef alias_template_id(SyntaxRef alias)
{
    SyntaxElement e;
    for (SyntaxElement part : alias.elements())
        if (part.is(SyntaxKind::DefiningTypeId))
            e = part;
    while (e && e.is_node()) {
        SyntaxRef n = e;
        if (n.is(SyntaxKind::SimpleTemplateId))
            return n;
        if (n.size() == 1)
            e = first_element(n.elements());
        else if (n.is(SyntaxKind::SimpleTypeSpecifier) && n.size() == 2 &&
                 first_element(n.elements())
                     .is(SyntaxKind::NestedNameSpecifier))
            e = last_element(n.elements());
        else
            return {};
    }
    return {};
}

/* [impl.clang] whether a, an argument of k's template-id, is one clang
   keeps substituted in an alias template's specialization of dependent
   arguments: an expression, not a type-id, that names one of the
   alias's parameters other than by that name alone, parenthesized or not
   (which is its argument): I<N + 1> is I<3 + 1>, Impl<sizeof...(R) != 0>
   names R */
bool SemanticAnalysis::kept_alias_argument(const KeptAliasArguments &k,
                                           SyntaxElement a)
{
    if (!a || a.is_token() || a.is(SyntaxKind::TypeId))
        return false;
    SyntaxElement inner = a;
    while (inner.is(SyntaxKind::PrimaryExpression) && inner.size() == 3 &&
           first_element(inner.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis) &&
           last_element(inner.elements())
               .is(PreprocessingOpOrPunc::RightParenthesis))
        inner = first_element(inner.elements(1));
    if (inner.is_token())
        return false;
    for (TokenIndex t = a.first_token(); t < a.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t name = tokens.identifier(t);
        for (Optional<sema::Declared> parameter : template_parameters_of(k))
            if (entity_table[parameter].name == name)
                return true;
    }
    return false;
}

/* the arguments of k's template-id, each passed to f until it returns
   true; whether one did */
template <class F> static bool any_alias_argument(SyntaxRef id, F f)
{
    for (SyntaxElement c : id.elements(1)) {
        if (!c.is(SyntaxKind::TemplateArgumentList)) {
            if (f(c))
                return true;
            continue;
        }
        SyntaxRef list = c;
        for (SyntaxElement part : list.elements())
            if (f(part))
                return true;
    }
    return false;
}

/* whether written, the template argument being analysed, is one of
   alias_arguments_kept's template-id that is kept (kept_alias_argument) */
bool SemanticAnalysis::alias_argument_kept(SyntaxElement written)
{
    const KeptAliasArguments k = alias_arguments_kept;
    if (!k.template_id || !written || written.is_token())
        return false;
    return any_alias_argument(k.template_id, [&](SyntaxElement a) {
        return !a.is_token() && a.first_token() == written.first_token() &&
               a.end_token() == written.end_token() &&
               kept_alias_argument(k, written);
    });
}

/* whether any argument of k's template-id is kept (kept_alias_argument) */
bool SemanticAnalysis::alias_keeps_arguments(const KeptAliasArguments &k)
{
    return any_alias_argument(k.template_id, [&](SyntaxElement a) {
        return kept_alias_argument(k, a);
    });
}

void SemanticAnalysis::set_alias_mangled_expansion(sema::Declared e,
                                                   QualifiedType t)
{
    for (AliasMangledExpansion &x : alias_mangled_expansions)
        if (x.specialization == e) {
            x.type = t;
            return;
        }
    alias_mangled_expansions.append({.specialization = e, .type = t});
}

QualifiedType
SemanticAnalysis::alias_mangled_expansion_of(Optional<sema::Declared> e) const
{
    for (const AliasMangledExpansion &x : alias_mangled_expansions)
        if (x.specialization == e)
            return x.type;
    return {};
}

/*
 * [temp.alias]/2: the type xs<a, r...> of template<int... I> using xs =
 * is<X, I...>, whose pack parameter `mixed` has several elements, an
 * expansion among them: is<X, a, r...>.  The alias's type-id is analysed
 * with I denoting itself, and the elements put where it is expanded.  False
 * where the type-id is no template-id that names I once, as I..., or
 * another argument is an expansion.
 */
bool SemanticAnalysis::mixed_pack_alias(
    TemplateRef at, const OwnedArray<TemplateArgument> &arguments,
    uint32_t mixed, TypeIndex &type)
{
    const FunctionTemplate ft = function_templates[at];
    const SyntaxRef id = alias_template_id(ft.definition);
    if (!id || !template_parameter_is_pack(ft.first_parameter + mixed))
        return false;
    const sema::Declared own = template_parameters_of(ft)[mixed].value();
    uint32_t named = 0;
    for (TokenIndex t = id.first_token(); t < id.end_token(); t++)
        if (tokens.identifier(t) == entity_table[own].name) {
            named++;
            if (!SyntaxElement::from_token(t + 1).is(
                    PreprocessingOpOrPunc::Ellipsis))
                return false;
        }
    if (named != 1)
        return false;
    OwnedArray<Optional<sema::Declared>> forwarded;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        Optional<sema::Declared> itself;
        if (i == mixed)
            itself = own;
        else if (arguments[i].kind == TemplateArgument::KindT::Pack)
            for (const TemplateArgument &x :
                 pack_arguments.run(arguments[i].value, arguments[i].count))
                if (x.count == UINT32_MAX)
                    return false;
        forwarded.append(itself);
    }
    ScopedValue in_scope(
        current_scope,
        argument_scope(ft.first_parameter, ft.parameter_count, arguments.data(),
                       declared_or_none(entity_table[ft.entity].enclosing),
                       {forwarded.data(), forwarded.size()}));
    ScopedValue horizon(lookup_horizon, horizon_of(ft.declaration));
    ScopedValue not_expanding(expanding, false);
    const size_t refusals = unsupported.size();
    DiagnosticsSuppressedIf hush(diagnostics, true);
    const Analysed<TypedefMeaning> written =
        alias_type(AliasDeclaration(ft.definition));
    unsupported.resize(refusals);
    if (written.result() != AnalysisResult::WellFormed ||
        written.value().type.cv())
        return false;
    const struct Type denoted = type_table[written.value().type.unqualified()];
    if (denoted.kind != Type::Kind::Dependent ||
        entity_table[denoted.entity].kind !=
            Entity::Kind::TemplateSpecialization)
        return false;
    const InstantiationRecord record =
        instantiations[entity_table[denoted.entity].instantiation];
    OwnedArray<TemplateArgument> spliced;
    for (uint32_t i = 0; i < record.argument_count; i++) {
        const TemplateArgument a =
            template_arguments[record.first_argument + i];
        if (a.kind != TemplateArgument::KindT::Pack) {
            spliced.append(a);
            continue;
        }
        OwnedArray<TemplateArgument> elements;
        for (uint32_t k = 0; k < a.count; k++) {
            const TemplateArgument x = pack_arguments[a.value + k];
            if (x.count != UINT32_MAX || x.template_entity != own) {
                elements.append(x);
                continue;
            }
            for (uint32_t m = 0; m < arguments[mixed].count; m++)
                elements.append(pack_arguments[arguments[mixed].value + m]);
        }
        spliced.append(make_pack({elements.data(), elements.size()}));
    }
    type = dependent_specialization(
        template_name_of(record.template_entity.value()), spliced);
    return true;
}

/* the type alias template function_templates[at] denotes with
   arguments (one per parameter, a pack's as one) */
AnalysisResult SemanticAnalysis::alias_template_specialization(
    SyntaxRef id, TemplateRef at, const OwnedArray<TemplateArgument> &arguments,
    TypeIndex &type, Optional<Qualifiers &> cv)
{
    const FunctionTemplate ft = function_templates[at];
    AnalysisResult r = AnalysisResult::WellFormed;
    /* an enclosing template's own pack expanded into the alias's pack
       (Numbers... unbound): its elements are not known.  Forwarded whole
       to a pack parameter (libc++'s __invoke_result_t<_Args...>), the
       parameter's name is bound to the enclosing pack itself, so that the
       alias denotes what its type-id with that pack written there would
       ([temp.alias]/2); anything else (__invoke_result_t<_Fn, _Args...>)
       is the dependent template-id itself ([temp.dep.type]/9), analysed
       again with the elements when the enclosing template is
       instantiated ([temp.variadic]/5) */
    OwnedArray<Optional<sema::Declared>> forwarded;
    /* the dependent template-id, whose type-id with the patterns of the
       expansions in its place is only mangled */
    bool opaque = false;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        const TemplateArgument &a = arguments[i];
        Optional<sema::Declared> whole;
        if (a.kind == TemplateArgument::KindT::Pack)
            for (const TemplateArgument &x :
                 pack_arguments.run(a.value, a.count)) {
                if (x.count != UINT32_MAX)
                    continue;
                Optional<sema::Declared> parameter =
                    template_parameters_of(ft)[i];
                bool same_non_type =
                    entity_table[x.template_entity].kind ==
                        Entity::Kind::None &&
                    entity_table[parameter].kind == Entity::Kind::None &&
                    (entity_table[x.template_entity].type ==
                         entity_table[parameter].type ||
                     contains_placeholder(entity_table[parameter].type));
                bool pattern = entity_table[x.template_entity].kind ==
                               Entity::Kind::DependentWritten;
                if (pattern && a.count == 1 &&
                    template_parameter_is_pack(ft.first_parameter + i))
                    opaque = true;
                else if (a.count != 1 ||
                         !template_parameter_is_pack(ft.first_parameter + i) ||
                         (entity_table[x.template_entity].kind !=
                              Entity::Kind::TypedefName &&
                          entity_table[x.template_entity].kind !=
                              Entity::Kind::TemplateEntity &&
                          !same_non_type)) {
                    if (mixed_pack_alias(at, arguments, i, type))
                        return AnalysisResult::WellFormed;
                    type = dependent_specialization(template_name_of(ft.entity),
                                                    arguments);
                    return AnalysisResult::WellFormed;
                }
                whole = x.template_entity;
            }
        forwarded.append(whole);
    }
    /* [temp.alias]/2: "when a template-id refers to the specialization of
       an alias template, it is equivalent to the associated type", which
       [temp.names]/7 requires to satisfy the template's associated
       constraints ([temp.constr.decl]/3); of dependent arguments, they
       cannot be checked yet, and the type is the defining-type-id with the
       arguments substituted, itself dependent (clang mangles it so) */
    if (!dependent_arguments(arguments)) {
        bool satisfied = true;
        VTRY_SET(r, template_constraints_satisfied(at, arguments, satisfied));
        /* [impl.clang] clang reports the unsatisfied constraint at the use;
           while a candidate is substituted, a deduction failure */
        if (!satisfied && substituting)
            return AnalysisResult::IllFormed;
        if (!satisfied)
            return ill_formed(
                id, "an alias template-id whose constraints are not satisfied",
                "temp.names");
    }
    sema::Scope scope =
        argument_scope(ft.first_parameter, ft.parameter_count, arguments.data(),
                       declared_or_none(entity_table[ft.entity].enclosing),
                       {forwarded.data(), forwarded.size()});
    sema::Scope saved_scope = scope_at(current_scope);
    const EntityMark entities_before = entity_mark();
    size_t refusals_before = unsupported.size();
    Analysed<TypedefMeaning> expansion = [&] {
        ScopedValue in_scope(current_scope, scope);
        ScopedValue horizon(lookup_horizon, horizon_of(ft.declaration));
        ScopedValue not_expanding(expanding, false);
        ScopedValue<AliasLocus> locus(
            substituted_alias, {.scope = scope,
                                .owner = entity_table[ft.entity].enclosing,
                                .first = ft.declaration.first_token()});
        ScopedValue<KeptAliasArguments> keep(alias_arguments_kept, {});
        DiagnosticsSuppressedIf hush(diagnostics, opaque);
        return alias_type(AliasDeclaration(ft.definition));
    }();
    r = expansion.result();
    QualifiedType t;
    if (r == AnalysisResult::WellFormed)
        t = expansion.value().type;
    /* [impl.clang] what clang mangles of the specialization of dependent
       arguments: the type-id with the value arguments that name the
       alias's parameters kept (alias_argument_kept), where they are */
    QualifiedType mangled;
    KeptAliasArguments kept;
    if (r == AnalysisResult::WellFormed && !opaque && !partial_arguments &&
        dependent_arguments(arguments) &&
        !depends_on_template_parameter(
            QualifiedType::make(t.unqualified(), cv_none))) {
        kept.template_id = alias_template_id(ft.definition);
        kept.first_parameter = ft.first_parameter;
        kept.parameter_count = ft.parameter_count;
    }
    if (kept.template_id && alias_keeps_arguments(kept)) {
        size_t refusals = unsupported.size();
        ScopedValue in_scope(current_scope, scope);
        ScopedValue horizon(lookup_horizon, horizon_of(ft.declaration));
        ScopedValue not_expanding(expanding, false);
        ScopedValue<AliasLocus> locus(
            substituted_alias, {.scope = scope,
                                .owner = entity_table[ft.entity].enclosing,
                                .first = ft.declaration.first_token()});
        ScopedValue<KeptAliasArguments> keep(alias_arguments_kept, kept);
        DiagnosticsSuppressedIf hush(diagnostics, true);
        Analysed<TypedefMeaning> again =
            alias_type(AliasDeclaration(ft.definition));
        if (again.result() == AnalysisResult::WellFormed)
            mangled = again.value().type;
        if (mangled.unqualified() == t.unqualified())
            mangled = QualifiedType();
        unsupported.resize(refusals);
    }
    if (opaque) {
        /* [temp.alias]/2: equivalent to the associated type, which
           [impl.clang] clang mangles; where it is not formed here, the
           template-id alone */
        unsupported.resize(refusals_before);
        type = dependent_specialization(template_name_of(ft.entity), arguments);
        if (r == AnalysisResult::WellFormed && !t.cv())
            entity_table.set(entity_table[type_table[type].entity],
                             &EntityDetails::alias_expansion, t);
        return AnalysisResult::WellFormed;
    }
    /* [impl.clang] a closure type created by substituting an alias template
       belongs to the function that substituted it; a closure type the
       alias only names (an argument, as __decay_t<_Poll>) keeps its
       scope */
    if (r == AnalysisResult::WellFormed &&
        type_table[t.unqualified()].kind == Type::Kind::ClassType) {
        const sema::Class c = class_of(t);
        if (c.is_lambda() && created_since(entities_before, c)) {
            Optional<sema::Scope> fn = optional_scope(saved_scope);
            while (fn &&
                   entity_table[index_of(fn)].kind != Entity::Kind::Function)
                fn = optional_scope(entity_table[index_of(fn)].enclosing);
            /* (a member alias template's lambda is the class's, which
               clang mangles S<int>::$_0: no function) */
            sema::Scope owner = scope_at(entity_table[ft.entity].enclosing);
            if (!owner.is_global() &&
                entity_table[owner].kind == Entity::Kind::ClassType)
                entity_table[c].enclosing = owner;
            else if (fn)
                entity_table[c].enclosing = saved_scope;
        }
    }
    /* an argument that makes the type ill-formed: [impl.clang] clang reports it
       at the alias template, with a note at the use; while a candidate is
       substituted, [temp.alias]/3's deduction failure */
    if (r == AnalysisResult::IllFormed && substituting)
        return r;
    if (r == AnalysisResult::IllFormed)
        return ill_formed(id,
                          "an alias template whose type-id is ill-formed for "
                          "these arguments",
                          "temp.alias");
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [ext:gnu_attributes] (a template-id has no typedef-name to keep it) */
    if (expansion.value().alignment)
        return not_supported_because(
            id, "ext.gnu", "an alias template with an alignment of its own");
    /* a cv-qualified type (alias<const T>) to a caller that takes its cv;
       the others refuse it rather than drop the cv */
    if (t.cv() && !cv)
        return not_supported_because(
            id, "temp.alias",
            "a cv-qualified alias template specialization in this context");
    /* [temp.alias]/4 (CWG 1558): "when a template-id refers to the
       specialization of an alias template ... any substitution failure in
       the template arguments of the template-id is a substitution failure
       of the instantiation": dependent arguments the type does not keep
       (void_t<typename T::type> is void) are substituted again with each
       instantiation, which a non-dependent type does not record; a
       partial specialization's are (substitute_specialization) */
    if (!partial_arguments &&
        !depends_on_template_parameter(
            QualifiedType::make(t.unqualified(), cv_none))) {
        if (dependent_arguments(arguments)) {
            /* the template-id itself, dependent: substituted again with
               each instantiation, where a failure is the deduction's */
            type = dependent_specialization(template_name_of(ft.entity),
                                            arguments);
            /* (the type it denotes, which [impl.clang] clang mangles) */
            entity_table.set(entity_table[type_table[type].entity],
                             &EntityDetails::alias_expansion,
                             QualifiedType::make(t.unqualified(), cv_none));
            if (mangled.unqualified())
                set_alias_mangled_expansion(
                    declared_of(type_table[type].entity),
                    QualifiedType::make(mangled.unqualified(), cv_none));
            if (cv)
                cv.value() = t.cv();
            return AnalysisResult::WellFormed;
        }
    }
    type = t.unqualified();
    if (cv)
        cv.value() = t.cv();
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
