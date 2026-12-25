/*
 * mangling/expressions-constraint.cpp: [abi:expressions] of a requires-clause, as written.
 */
#include "mangling-internal.h"

namespace cplusplus
{

/*
 * [abi:expressions] of t's requires-clause c, as written
 * (expression_of_written).  [impl.clang] it is mangled unsubstituted: its
 * names are looked up from t's declaration, and a template parameter keeps
 * its level.
 */
bool ItaniumMangler::expression_of_constraint(sema::Declared t, SyntaxElement c)
{
    EntityIndex level_of = 0;
    if (constraint_level(t))
        level_of = t;
    ScopedValue<bool> constraint(constraint_clause, true);
    ScopedValue<EntityIndex> in_template(encoding_template, t);
    ScopedValue<EntityIndex> in_level(leveled_template, level_of);
    ScopedValue<uint32_t> unbound(written_count, 0);
    return expression_of_written(c);
}

/* [abi:expressions] <expression> ::= rq <requirement>+ E
                                  ::= rQ <bare-function-type> _ <requirement>+ E
   the second with local parameters, which the requirements name as
   <function-param>s */
ItaniumMangler::Form
ItaniumMangler::requires_expression_of_written(SyntaxElement expression)
{
    RequiresExpressionWritten written;
    if (expression.is(SyntaxKind::RequiresExpression))
        written = RequiresExpression(expression).written();
    if (!written)
        return Form::None;
    RequirementBodyBraced body = RequirementBody(written.body()).braced();
    if (!body || !body.requirements())
        return Form::Failed;
    OwnedArray<SemanticAnalysis::RequirementParameter> parameters;
    if (written.parameters()) {
        QualifiedType signature;
        if (!analysis.constraint_requirement_parameters(
                analysis.template_name_of(encoding_template),
                written.parameters(), signature, parameters))
            return Form::Failed;
        enc.write(Terminal::RQRequiresParameters);
        if (!bare_function_type(signature))
            return Form::Failed;
        enc.write(Terminal::Underscore);
    } else {
        enc.write(Terminal::RqRequiresExpression);
    }
    ScopedValue<
        Optional<const OwnedArray<SemanticAnalysis::RequirementParameter> &>>
        in_parameters(requirement_parameters, parameters);
    for (SyntaxElement requirement :
         body.requirements().items(SyntaxKind::RequirementSeq)) {
        if (requirement.is(SyntaxKind::SimpleRequirement)) {
            SimpleRequirementWritten simple =
                SimpleRequirement(requirement).written();
            enc.write(Terminal::XRequirement);
            if (!simple || !expression_of_written(simple.expression()))
                return Form::Failed;
        } else if (requirement.is(SyntaxKind::TypeRequirement)) {
            /* T <type>: typename N<args>; as the type it names, typename
               N::A<args>; whole */
            SyntaxElement named = requirement;
            if (requirement.size() == 3)
                for (SyntaxElement part : requirement.elements())
                    if (part.is(SyntaxKind::SimpleTemplateId))
                        named = part;
            enc.write(Terminal::TTypeRequirement);
            if (!constraint_written_type(
                    analysis.declared_of(encoding_template), named))
                return Form::Failed;
        } else if (!requirement.is(SyntaxKind::CompoundRequirement) ||
                   !compound_requirement(
                       analysis.declared_of(encoding_template), requirement)) {
            return Form::Failed;
        }
    }
    enc.write(Terminal::EEnd);
    return Form::Mangled;
}

/* the function the callee of a call in a requires-clause names alone, one
   of a namespace or a static member and no template: clang names it ([impl.clang]) */
EntityIndex ItaniumMangler::constraint_callee(SyntaxElement callee) const
{
    if (!in_constraint() || requirement_parameters || !callee.is_identifier())
        return 0;
    Optional<sema::Declared> called = analysis.constraint_name(
        analysis.declaring_scope(encoding_template), callee.token());
    if (!called)
        return 0;
    const Entity &x = analysis.entity_table[called];
    if (x.kind != Entity::Kind::Function || x.details().next_overload ||
        x.instantiation || x.nonstatic_member)
        return 0;
    return analysis.index_of(called);
}

/* { e } noexcept -> C<args>; in t's requires-clause, C a concept named
   unqualified */
bool ItaniumMangler::compound_requirement(sema::Declared t, SyntaxElement req)
{
    CompoundRequirementWritten written = CompoundRequirement(req).written();
    if (!written)
        return false;
    enc.write(Terminal::XRequirement);
    if (!expression_of_written(written.expression()))
        return false;
    if (written.noexcept_keyword())
        enc.write(Terminal::NNoexceptRequirement);
    if (!written.return_type())
        return true;
    ReturnTypeRequirementWritten return_type =
        ReturnTypeRequirement(written.return_type()).written();
    TypeConstraintNamed q;
    if (return_type && return_type.constraint().is(SyntaxKind::TypeConstraint))
        q = return_type.constraint().type_constraint().named();
    if (!q || !q.concept_name().is_identifier())
        return false;
    enc.write(Terminal::RReturnTypeRequirement);
    return type_constraint(t, return_type.constraint());
}

/* the namespace a nested-name-specifier written in t's requires-clause
   names, one or more namespaces (the first found from t's scope, as
   written: std, not its inline namespace); false for another */
bool ItaniumMangler::constraint_namespace(sema::Declared t,
                                          SyntaxElement qualifier,
                                          EntityIndex &scope) const
{
    scope = 0;
    OwnedArray<SyntaxElement> names;
    if (!qualifier_name_list(qualifier, names))
        return false;
    for (SyntaxElement name : names) {
        if (!name.is_identifier())
            return false;
        Optional<sema::Declared> next = {};
        if (!scope)
            next = analysis.constraint_name(analysis.declaring_scope(t),
                                            name.token());
        else
            next = analysis.constraint_member(analysis.scope_at(scope),
                                              name.token());
        if (!next ||
            analysis.entity_table[next].kind != Entity::Kind::NamespaceEntity)
            return false;
        scope = analysis.index_of(next);
    }
    return true;
}

/* one type argument written in t's requires-clause */
bool ItaniumMangler::type_argument_of_constraint(sema::Declared t,
                                                 SyntaxElement written)
{
    SyntaxElement a = written;
    /* (a pack expansion: the type-id's '...') */
    SyntaxElement pattern = expansion_pattern(a);
    bool expansion = static_cast<bool>(pattern);
    SyntaxElement whole = a;
    if (expansion)
        a = pattern;
    /* a type-id that is one template parameter's name */
    while (a.is(SyntaxKind::TypeId, SyntaxKind::TypeSpecifierSeq) &&
           only_child(a))
        a = only_child(a);
    /* [abi:mangle.decltype] a decltype, whose names the template's
       declaration binds: Dt or DT <expression> E; expanded, after Dp */
    DecltypeSpecifierWritten decltype_;
    if (a.is(SyntaxKind::DecltypeSpecifier))
        decltype_ = a.decltype_specifier().written();
    SyntaxElement operand;
    if (decltype_)
        operand = decltype_.operand();
    if (operand && (requirement_parameters ||
                    (operand.is_token() &&
                     analysis.function_parameter_position(
                         analysis.template_name_of(t), operand.token())))) {
        if (expansion)
            enc.write(Terminal::DpPackExpansion);
        if (operand.is_token() || member_access_any(operand))
            enc.write(Terminal::DtDecltypeEntity);
        else
            enc.write(Terminal::DTDecltypeExpression);
        if (!expression_of_written(operand))
            return false;
        enc.write(Terminal::EEnd);
        enc.add_candidate(Candidate());
        return true;
    }
    /* (other expansions are not mangled yet) */
    if (expansion)
        a = whole;
    /* a member alias of a partial specialization's class: its type in the
       partial specialization's parameters */
    QualifiedType aliased;
    if (a.is_token() &&
        analysis.constraint_partial_member_alias(
            analysis.declared_or_none(partial_class), a.token(), aliased)) {
        /* (the class's level: T_, not a leveled parameter) */
        ScopedValue<EntityIndex> in_level(leveled_template, 0);
        ScopedValue<EntityIndex> in_alias(partial_alias_pattern, t);
        return type(aliased);
    }
    /* [abi:mangle.template-arg] a qualified class template name as a
       template-template argument (e.g. absl::FunctionRef): its <name> */
    if (!a.is_token() &&
        a.is(SyntaxKind::QualifiedId, SyntaxKind::SimpleTypeSpecifier)) {
        SyntaxElement qual, u;
        if (a.is(SyntaxKind::QualifiedId)) {
            QualifiedId q(a);
            qual = q.nested_name_specifier();
            u = q.unqualified_id();
        } else if (a.size() == 2) {
            /* (a nested-name-specifier and a name, read in order) */
            size_t k = 0;
            for (SyntaxElement part : a.elements()) {
                if (k++ == 0)
                    qual = part;
                else
                    u = part;
            }
            if (!qual.is(SyntaxKind::NestedNameSpecifier))
                qual = SyntaxElement();
        }
        EntityIndex scope = 0;
        if (qual && u.is_token() && constraint_namespace(t, qual, scope)) {
            if (Optional<sema::Declared> ct =
                    analysis.constraint_class_template(analysis.scope_at(scope),
                                                       u.token()))
                return name(ct.value());
        }
    }
    /* another type (an alias template's specialization, a typename, ...):
       analysed in the template's parameter scope; otherwise a non-type
       expression template argument ([abi:mangle.template-arg]: X <expression>
       E) */
    /* (a member alias of the class the function is a member of, using
       Base = maybe_const<C, V>;: [impl.clang] the type its type-id names in
       the template's parameters) */
    auto emit_param = [&](sema::Declared pe) {
        if (!analysis.template_template_parameter(pe) &&
            record(analysis.entity_table[pe].type).kind !=
                Type::Kind::TemplateParameter) {
            enc.write(Terminal::XTemplateArgExpression);
            if (!template_param_of_constraint(t, pe))
                return false;
            enc.write(Terminal::EEnd);
            return true;
        }
        return template_param_of_constraint(t, pe);
    };
    if (a.is_token()) {
        Optional<sema::Declared> own_pe = analysis.constraint_parameter(
            analysis.template_name_of(t), a.token());
        if (own_pe && analysis.constraint_parameter_is_own(
                          analysis.template_name_of(t), own_pe.value()))
            return emit_param(own_pe.value());
    }
    TokenIndex alone{};
    if (a.is_token())
        alone = a.token();
    else if (a.end_token() == a.first_token() + 1)
        alone = a.first_token();
    if (alone)
        if (SyntaxElement alias_type_id =
                analysis.constraint_member_alias_type_id(
                    analysis.class_or_none(constraint_members), alone))
            return constraint_written_type(t, alias_type_id);
    if (!a.is_token()) {
        const size_t before = enc.position().bytes;
        if (constraint_written_type(t, written))
            return true;
        /* (a type the mangler has no rule for, no expression) */
        if (enc.position().bytes != before)
            return false;
        enc.write(Terminal::XTemplateArgExpression);
        if (!expression_of_constraint(t, a))
            return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    Optional<sema::Declared> pe =
        analysis.constraint_parameter(analysis.template_name_of(t), a.token());
    if (!pe)
        pe = analysis.constraint_alias_parameter(
            analysis.template_name_of(t), a.token(),
            analysis.class_or_none(constraint_members));
    if (pe)
        return emit_param(pe.value());
    /* a fundamental type keyword (int, long, char, ...) */
    FundamentalType ft = simple_type_keyword_alone(a.keyword());
    if (ft != FundamentalType::None)
        return builtin_type(ft);
    /* a literal, an enumerator or a variable: its <expr-primary> */
    if (written_argument_is_primary(a))
        return expression_of_written(a);
    /* [abi:mangle.template-arg] an unqualified class template name as a
       template-template argument (e.g. FunctionRef): its <name> */
    if (Optional<sema::Declared> ct = analysis.constraint_class_template(
            analysis.declaring_scope(t), a.token()))
        return name(ct.value());
    /* a class of the template's scope */
    if (Optional<sema::Class> k =
            analysis.constraint_class(analysis.declaring_scope(t), a.token()))
        return type(analysis.entity_table[k.value()].type);
    /* a member alias of a class template's: the type it names in the
       template's parameters */
    return constraint_written_type(t, written);
}

/* the <template-args> of a template-id c written in t's requires-clause:
   I, each argument (one of t's parameters, a fundamental type keyword or
   a class of t's scope), E */
bool ItaniumMangler::template_args_of_constraint(sema::Declared t,
                                                 SyntaxElement c)
{
    enc.write(Terminal::ITemplateArgs);
    /* (more than one argument: a template-argument-list) */
    OwnedArray<SyntaxElement> written;
    template_arguments_written(c, written);
    for (SyntaxElement a : written) {
        /* (the ... of a pattern Ts &... stands apart: constraint_type took
           it with the pattern) */
        if (a.is(PreprocessingOpOrPunc::Ellipsis))
            continue;
        if (!type_argument_of_constraint(t, a))
            return false;
    }
    enc.write(Terminal::EEnd);
    return true;
}

/* a type written in t's requires-clause, analysed in the template's
   parameter scope, its template parameters keeping their level */
bool ItaniumMangler::constraint_written_type(sema::Declared t,
                                             SyntaxElement written)
{
    QualifiedType argument;
    if (!analysis.constraint_type(analysis.template_name_of(t), written,
                                  argument,
                                  analysis.class_or_none(constraint_members)))
        return false;
    EntityIndex level_of = 0;
    if (constraint_level(t))
        level_of = t;
    ScopedValue<EntityIndex> in_template(encoding_template, t);
    ScopedValue<EntityIndex> in_level(leveled_template, level_of);
    return type(argument);
}

/* the number of class template specializations t is a member of; for a
   generic lambda's call operator, of function template specializations
   too */
uint64_t ItaniumMangler::constraint_level(sema::Declared t) const
{
    const Entities &table = analysis.entity_table;
    uint64_t level = 0;
    bool lambda = static_cast<bool>(table[table[t].enclosing].details().lambda);
    for (sema::Scope s = analysis.scope_at(table[t].enclosing); !s.is_global();
         s = s.parent()) {
        if (table[s].instantiation && table[s].kind == Entity::Kind::ClassType)
            level++;
        /* (the specialization of the function template holding the lambda) */
        if (lambda && table[s].kind == Entity::Kind::Function &&
            table[s].instantiation)
            level++;
    }
    return level;
}

/* [impl.clang]: a type-constraint of t's: its concept as a <name>, with
   the template-args written, the concept then a substitution candidate
   ([abi:mangling-compression]'s template-prefix) */
bool ItaniumMangler::type_constraint(sema::Declared t, SyntaxElement q)
{
    TypeConstraintNamed named;
    if (q.is(SyntaxKind::TypeConstraint))
        named = q.type_constraint().named();
    if (!named || !named.concept_name().is_token())
        return false;
    Optional<sema::Declared> found = {};
    if (named.nested_name_specifier()) {
        EntityIndex scope = 0;
        if (!constraint_namespace(t, named.nested_name_specifier(), scope))
            return false;
        found = analysis.constraint_member(analysis.scope_at(scope),
                                           named.concept_name().token());
    } else {
        found = analysis.constraint_name(analysis.declaring_scope(t),
                                         named.concept_name().token());
    }
    if (!found)
        return false;
    /* C and C<>: the concept's name alone */
    if (!named.arguments())
        return name(found.value());
    return template_id_of_constraint(t, found.value(), q);
}

/* the template-id q written in t's requires-clause, of the concept or
   variable template found */
bool ItaniumMangler::template_id_of_constraint(sema::Declared t,
                                               sema::Declared found,
                                               SyntaxElement q)
{
    /* (a substituted template-prefix of a namespace's member is still a
       nested-name's) */
    const sema::Scope scope = analysis.entity_table[found].enclosing;
    bool wrapped = !scope.is_global() && !is_std(scope);
    /* [abi:mangle.name] <name> ::= <unscoped-template-name> <template-args>
       or <nested-name> ::= N <template-prefix> <template-args> E, the
       template-prefix the concept's prefix and name, or its substitution */
    if (wrapped)
        enc.write(Terminal::NNestedName);
    if (!substitution(found)) {
        if (wrapped) {
            if (!prefix(scope) || !unqualified_name(found))
                return false;
        } else if (!unscoped_name(found)) {
            return false;
        }
        add_candidate(found);
    }
    if (!template_args_of_constraint(t, q))
        return false;
    if (wrapped)
        enc.write(Terminal::EEnd);
    return true;
}

/* [impl.clang] whether what is written in t's requires-clause names a
   template parameter, or a member of a class template's specialization that
   may depend on one: an alias of a type that names neither does not */
bool ItaniumMangler::constraint_depends(sema::Declared t, SyntaxElement written,
                                        unsigned depth) const
{
    if (!written.is_node())
        return depends_in_constraint(t, written.token(), depth);
    const TokenIndex end = written.end_token();
    for (TokenIndex k = written.first_token(); k < end; k++)
        if (depends_in_constraint(t, k, depth))
            return true;
    return false;
}

bool ItaniumMangler::depends_in_constraint(sema::Declared t, TokenIndex k,
                                           unsigned depth) const
{
    const uint32_t id = analysis.token_identifier(k);
    /* (a member named after its qualifier: the qualifier's names tell) */
    if (!id || analysis.token_is_qualified(k))
        return false;
    if (analysis.constraint_parameter(analysis.template_name_of(t), k) ||
        analysis.function_parameter_position(analysis.template_name_of(t), k))
        return true;
    if (requirement_parameters)
        for (size_t i = 0; i < requirement_parameters->size(); i++)
            if ((*requirement_parameters)[i].name == id)
                return true;
    /* (an alias template's parameter: what it is bound to may depend) */
    for (const auto &b :
         analysis.written_bindings.run(written_first, written_count))
        if (b.identifier == id)
            return true;
    const Optional<sema::Class> members =
        analysis.class_or_none(constraint_members);
    Optional<sema::Declared> named;
    if (members)
        named = members->scope().bound(analysis.token_identifier(k));
    if (!named)
        named = analysis.constraint_name(analysis.declaring_scope(t), k);
    if (!named)
        return false;
    const Entity &x = analysis.entity_table[named];
    if (x.enclosing.is_global() ||
        !analysis.entity_table[x.enclosing].instantiation)
        return false;
    if (x.kind != Entity::Kind::TypedefName || !x.first_declaration ||
        depth > 8)
        return true;
    const SyntaxElement aliased = analysis.aliased_type(
        analysis.entity_table.declaration(x.first_declaration).node);
    return !aliased || constraint_depends(t, aliased, depth + 1);
}

/* [impl.clang] a variable template's template-id in a requires-clause, none
   of whose arguments depends on a template parameter: the specialization is
   known, and named by its symbol, L _Z <encoding> E.  scope is its
   qualifier's namespace; None: another template-id */
ItaniumMangler::Form
ItaniumMangler::known_specialization_of_constraint(SyntaxElement id,
                                                   EntityIndex scope)
{
    const sema::Declared t = analysis.declared_of(encoding_template);
    const SimpleTemplateIdTemplateId written = template_id_written(id);
    if (!written || !written.name().is_identifier())
        return Form::None;
    Optional<sema::Declared> found;
    if (scope)
        found = analysis.constraint_member(analysis.scope_at(scope),
                                           written.name().token());
    else
        found = analysis.constraint_name(analysis.declaring_scope(t),
                                         written.name().token());
    if (!analysis.names_variable_template(found))
        return Form::None;
    const sema::Scope home = analysis.entity_table[found].enclosing;
    if (!home.is_global() &&
        analysis.entity_table[home].kind != Entity::Kind::NamespaceEntity)
        return Form::None;
    OwnedArray<SyntaxElement> arguments;
    template_arguments_written(id, arguments);
    for (SyntaxElement a : arguments)
        if ((!a.is(SyntaxKind::TypeId) && !written_argument_is_primary(a)) ||
            constraint_depends(t, a, 0))
            return Form::None;
    enc.write(Terminal::LZExternalName);
    if (!template_id_of_constraint(t, found.value(), id))
        return Form::Failed;
    enc.write(Terminal::EEnd);
    return Form::Mangled;
}

/*
 * One of t's template parameters in t's requires-clause.  [impl.clang]: the
 * clause is mangled unsubstituted, so a parameter keeps its level
 * ([abi:mangle.template-param]):
 *
 *     <template-param> ::= T_
 *                      ::= T <parameter-2 non-negative number> _
 *
 * and, for a parameter of an enclosing level, clang's TL forms of a later
 * revision of the ABI than work/spec/itanium-abi-grammar.tsv has: TL, the level
 * L-1 as a non-negative number, then __ for the first parameter or _, the
 * parameter-2 number and _.
 *
 * L the number of class templates the parameter's own is a member of (0:
 * T_); a parameter of another level is a candidate of its own, not the type T_ names.
 */
bool ItaniumMangler::template_param_of_constraint(EntityIndex t,
                                                  sema::Declared parameter)
{
    const Entities &table = analysis.entity_table;
    uint64_t level = constraint_level(analysis.declared_of(t));
    const bool own = analysis.constraint_parameter_is_own(
        analysis.template_name_of(t), analysis.declared_of(parameter));
    if (level && !own)
        level = analysis.enclosing_parameter_level(
            analysis.template_name_of(t), analysis.declared_of(parameter));
    if (!level) {
        /* [abi:mangling-compression] a template template-parameter named
           as an argument is a candidate, the one its specializations'
           <template-template-param> adds */
        if (analysis.template_template_parameter(
                analysis.declared_of(parameter))) {
            if (!substitution(parameter)) {
                template_param(table[parameter].value);
                add_candidate(parameter);
            }
            return true;
        }
        /* a non-type parameter (its type is the value's, not the
           parameter's): T_ or T <n> _ alone */
        if (record(table[parameter].type).kind !=
            Type::Kind::TemplateParameter) {
            template_param(table[parameter].value);
            return true;
        }
        /* [impl.clang] a candidate apart from the own parameter's T_ when
           only one of the two is a pack */
        if (!own &&
            analysis.outer_parameter_clashes(analysis.template_name_of(t),
                                             analysis.scope_at(parameter))) {
            if (!substitution(parameter)) {
                template_param(table[parameter].value);
                add_candidate(parameter);
            }
            return true;
        }
        ScopedValue<EntityIndex> unleveled(leveled_template, 0);
        return type(table[parameter].type);
    }
    /* (a type parameter is a type, a candidate; a non-type one an
       expression operand, never) */
    bool is_type =
        record(table[parameter].type).kind == Type::Kind::TemplateParameter;
    if (is_type && substitution(parameter))
        return true;
    uint64_t position = table[parameter].value;
    enc.write(Terminal::TLLeveledTemplateParam);
    enc.number(level - 1);
    enc.write(Terminal::Underscore);
    if (position)
        enc.number(position - 1);
    enc.write(Terminal::Underscore);
    if (!is_type)
        return true;
    add_candidate(parameter);
    return true;
}

} // namespace cplusplus
