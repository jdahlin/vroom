/*
 * variable-template.cpp: Variable templates ([temp.pre]/1, [temp.inst]/7): a
 * variable template's declaration, its specializations and their
 * instantiation.
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"
#include "common/span.h"

namespace cplusplus
{

TemplateRef SemanticAnalysis::variable_template_of(
    Optional<sema::Declared> e_declared) const
{
    Optional<sema::Declared> e = e_declared;
    return template_of_form(e, &FunctionTemplate::is_variable);
}

/*
 * [temp.pre]/1: "A template defines a family of classes, functions, or
 * variables"; /5: "the init-declarator-list in the declaration shall
 * contain at most one declarator".  One
 * at namespace scope, not declared before, whose init-declarator has an
 * initializer: its decl-specifier-seq and declarator are analysed with the
 * template-parameters' types, the initializer per specialization
 * (instantiate_variable).
 */
AnalysisResult
SemanticAnalysis::variable_template_definition(SyntaxRef n,
                                               SyntaxRef declaration)
{
    sema::Scope outer = current_scope;
    OwnedArray<SyntaxRef> parameters;
    /* [temp.names]/8: a requires-clause, checked where a template-id
       names the template; a member's (whose out-of-class definitions and
       specializations must repeat it, [temp.over.link]/6) has no rules */
    const bool constrained = current_scope.namespace_scope() && !defining_class;
    VTRY(r, template_head_parameters(n, parameters, true, constrained, false,
                                     true));
    uint32_t skip = attributes_without_effect_before(declaration);
    auto item = first_element(declaration.elements(skip + 1));
    if (item.is(SyntaxKind::MemberDeclaratorList) && item.size() == 1)
        item = first_element(item.elements());
    bool has_init = false, has_definition = false;
    SyntaxElement decl_part = item;
    if (item.is(SyntaxKind::InitDeclarator, SyntaxKind::MemberDeclarator)) {
        if (item.size() != 2 ||
            first_element(item.elements(1)).is(SyntaxKind::RequiresClause))
            return not_supported_because(n, "temp.pre",
                                         "a variable template declarator with "
                                         "a requires-clause or extra parts");
        decl_part = first_element(item.elements());
        has_init = true;
    } else if (declaration.is(SyntaxKind::SimpleDeclaration)) {
        /* (no initializer: the declaration is a definition) */
        has_definition = true;
    } else if (!declaration.is(SyntaxKind::MemberDeclaration)) {
        return not_supported_because(
            n, "temp.pre", "a variable template in this kind of declaration");
    }
    /* (the name is not known before the declarator: the template-parameters
       are checked against it below) */
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, 0, index, scope,
                                         first));
    if (default_missing_after_one(parameters))
        return not_supported_because(n, "temp.param",
                                     "a variable template parameter with no "
                                     "default after a defaulted one");
    sema::Scope saved_scope = current_scope;
    Qualifiers saved_cv = function_cv;
    RefQualifier saved_ref = function_ref;
    current_scope = scope;
    ScopedValue member_scope(template_member_scope, scope);
    /* [class.access]/6, /7: the decl-specifier-seq and the qualified
       declarator-id of a member's definition outside its class (A::B<T>::m,
       with a private B) have the access of the class (the plain names
       before the first template-id) */
    Optional<sema::Scope> declarator_context =
        optional_scope(scope_of(declarator_access_class(declaration)));
    if (!declarator_context)
        declarator_context = access_class;
    ScopedValue<Optional<sema::Scope>> declarator_access(access_class,
                                                         declarator_context);
    Specified s;
    DeclaratorMeaning m;
    /* [dcl.spec.auto]/4: a placeholder in a variable template's
       declaration with an initializer; deduced in each specialization */
    placeholder_allowed = has_init;
    r = decl_specifier_seq(first_element(declaration.elements(skip)), s, false);
    placeholder_allowed = false;
    QualifiedType type = s.type;
    if (r == AnalysisResult::WellFormed) {
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        r = declarator(declaration, decl_part, type, m);
        if (r == AnalysisResult::WellFormed)
            r = misplaced_function_qualifiers(declaration, type, false);
    }
    current_scope = saved_scope;
    function_cv = saved_cv;
    function_ref = saved_ref;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [basic.def]/2: extern without an initializer declares the template
       without defining it */
    if (s.extern_ && !has_init && m.qualifier.is_global() &&
        declaration.is(SyntaxKind::SimpleDeclaration)) {
        /* [dcl.constexpr]/9: "a constexpr specifier used in an object
           declaration declares the object as const.  Such an object ...
           shall be initialized": a definition */
        if (s.constexpr_)
            return ill_formed(n,
                              "a constexpr variable declaration shall be a "
                              "definition",
                              "dcl.constexpr");
        has_definition = false;
    }
    if (!m.has_id || m.qualified_namespace || !s.has_type || s.typedef_ ||
        (s.extern_ && (has_init || !m.qualifier.is_global() ||
                       !declaration.is(SyntaxKind::SimpleDeclaration))) ||
        s.declares_enumeration ||
        (s.gnu_flags.without(GnuFlag::DefaultVisibility)) || s.aligned ||
        m.operator_function || m.literal_operator ||
        type_table[type.unqualified()].kind == Type::Kind::Function ||
        type_table[type.unqualified()].kind == Type::Kind::None)
        return not_supported_because(n, "temp.pre",
                                     "a variable template declaration with "
                                     "specifiers or a type not handled");
    for (SyntaxElement k :
         first_element(declaration.elements(skip)).elements()) {
        if (k.is(SyntaxKind::ClassSpecifier,
                 SyntaxKind::ElaboratedTypeSpecifier,
                 SyntaxKind::EnumSpecifier))
            return not_supported_because(n, "temp.pre",
                                         "a variable template whose specifiers "
                                         "declare a class or enumeration");
    }
    uint32_t name = tokens.identifier(m.id);
    /* [temp.mem]/1: out-of-class definition of a static data member template */
    /* (without an initializer too: a definition, [basic.def]/2) */
    if (!m.qualifier.is_global()) {
        if (entity_table[m.qualifier].kind != Entity::Kind::ClassType)
            return not_supported_because(n, "temp.pre",
                                         "a qualified variable template other "
                                         "than a static member definition");
        Optional<sema::Declared> prior = m.qualifier.bound(name);
        TemplateRef vt = variable_template_of(prior);
        /* (an in-class initializer of one that is not inline is no
           definition, [class.static.data]/4) */
        bool defined = vt && function_templates[vt].definition;
        if (defined &&
            function_templates[vt].definition.is(
                SyntaxKind::MemberDeclaration) &&
            !is_explicit_specialization(m.qualifier.to_class()) &&
            !member_variable_template_defined(vt))
            defined = false;
        if (!vt || defined ||
            function_templates[vt].parameter_count != parameters.size() ||
            !same_template_parameters(first,
                                      function_templates[vt].first_parameter,
                                      function_templates[vt].parameter_count))
            return not_supported_because(n, "temp.pre",
                                         "a static member template definition "
                                         "that matches no declaration");
        FunctionTemplate &record = function_templates[vt];
        /* [class.static.data]/4: "the namespace scope definition shall not
           contain an initializer" when the class's declaration has one */
        if (has_init && record.declarator &&
            record.declarator.is(SyntaxKind::MemberDeclaration) &&
            declares_initializer(record.declarator))
            return ill_formed(n,
                              "a static data member template with an "
                              "in-class initializer is defined again with "
                              "one",
                              "class.static.data");
        VTRY(merged, merge_template_defaults(n, record.first_parameter, first,
                                             record.parameter_count, false));
        /* (without an initializer the class's declaration keeps giving
           the value, [class.static.data]/4) */
        if (has_init || !record.declarator ||
            !declares_initializer(record.declarator)) {
            record.declaration = n;
            record.declarator = declaration;
            record.first_parameter = first;
            set_template_of_parameters(
                entity_table[record.entity].template_record, first,
                record.parameter_count);
        }
        record.definition = declaration;
        entity_table[record.entity].defined = true;
        return AnalysisResult::WellFormed;
    }
    if (Optional<sema::Declared> prior = outer.bound(name)) {
        /* [basic.def.odr]: a second definition of a variable template.
           A redeclaration without one has no rules yet */
        TemplateRef vt = variable_template_of(prior);
        if (vt && function_templates[vt].definition &&
            (has_init || has_definition))
            return ill_formed(n, "a variable template is defined again",
                              "basic.def.odr");
        /* [temp.pre]/2: the definition of a variable template declared
           before (extern, no initializer) with the same template-parameters
           and type */
        /* the declared type is compared as written: a name that stands for
           another parameter in the other head is not told apart */
        bool permuted = false;
        if (vt && function_templates[vt].parameter_count == parameters.size())
            for (uint32_t i = 0; i < parameters.size(); i++)
                for (uint32_t j = 0; j < parameters.size(); j++) {
                    Optional<sema::Declared> mine =
                        template_parameter_entities[first + i];
                    Optional<sema::Declared> theirs =
                        template_parameter_entities
                            [function_templates[vt].first_parameter + j];
                    if (i != j && mine && theirs && entity_table[mine].name &&
                        entity_table[mine].name == entity_table[theirs].name)
                        permuted = true;
                }
        if (vt && !permuted && !function_templates[vt].definition &&
            (has_init || has_definition) &&
            function_templates[vt].parameter_count == parameters.size() &&
            same_template_parameters(first,
                                     function_templates[vt].first_parameter,
                                     function_templates[vt].parameter_count) &&
            function_templates[vt].declarator &&
            declared_type_text_matches(function_templates[vt].declarator,
                                       declaration)) {
            FunctionTemplate &record = function_templates[vt];
            VTRY(merged,
                 merge_template_defaults(n, record.first_parameter, first,
                                         record.parameter_count, false));
            record.declaration = n;
            record.declarator = declaration;
            record.first_parameter = first;
            set_template_of_parameters(
                entity_table[record.entity].template_record, first,
                record.parameter_count);
            record.definition = declaration;
            entity_table[record.entity].defined = true;
            return AnalysisResult::WellFormed;
        }
        /* [temp.pre]/2, [basic.def]/2: a redeclaration that is no
           definition (extern), of the same template-parameters and type
           as written: the template's defaults merge */
        if (vt && !permuted && !has_init && !has_definition &&
            entity_table[prior].enclosing == outer &&
            !entity_table.bound_by_using(outer, name) &&
            function_templates[vt].parameter_count == parameters.size() &&
            same_template_parameters(first,
                                     function_templates[vt].first_parameter,
                                     function_templates[vt].parameter_count) &&
            function_templates[vt].declarator &&
            declared_type_text_matches(function_templates[vt].declarator,
                                       declaration)) {
            FunctionTemplate &record = function_templates[vt];
            VTRY(merged,
                 merge_template_defaults(n, record.first_parameter, first,
                                         record.parameter_count, false));
            return AnalysisResult::WellFormed;
        }
        /* [basic.scope.declarative]/4: a
           variable template beside a variable, function, type or
           namespace of its name declared in the scope itself
           (clang's "redefinition as different kind of symbol") */
        Entity::Kind k = entity_table[prior].kind;
        if (!vt && k != Entity::Kind::None &&
            entity_table[prior].enclosing == outer &&
            !entity_table.bound_by_using(outer, name))
            return ill_formed(n,
                              "a variable template's name is already "
                              "declared in the scope as another kind of "
                              "entity",
                              "basic.scope.declarative");
        /* [temp.over.link]/6: a redeclaration's template-head is
           equivalent */
        if (vt && function_templates[vt].parameter_count != parameters.size())
            return ill_formed(n,
                              "a variable template is redeclared with "
                              "another template-head",
                              "temp.over.link");
        /* [temp.over.link]/6: parameters of other kinds.  A template
           template-parameter's head names outer parameters the comparison
           below does not map: not judged */
        bool nested_heads = false;
        for (const auto &parameter : parameters) {
            TemplateParameterParts form;
            if (template_parameter_form(parameter, form) &&
                form.template_template)
                nested_heads = true;
        }
        if (vt && !permuted && !nested_heads &&
            !same_template_parameters(
                first, function_templates[vt].first_parameter,
                function_templates[vt].parameter_count, false))
            return ill_formed(n,
                              "a variable template is redeclared with "
                              "another template-head",
                              "temp.over.link");
        /* [namespace.udecl]: beside a name a using-declaration brought */
        if (entity_table.bound_by_using(outer, name) &&
            entity_table[prior].enclosing != outer)
            return ill_formed(n,
                              "a variable template conflicts with the target "
                              "of a using-declaration",
                              "namespace.udecl");
        /* [basic.link]/11: the types of all declarations of a variable
           are identical: a template parameter alone and a fundamental
           type never are ([impl.clang] "redeclaration of 'v' with a
           different type") */
        if (vt && function_templates[vt].declarator) {
            WrittenVariableType before =
                written_variable_type(function_templates[vt].declarator,
                                      function_templates[vt].first_parameter,
                                      function_templates[vt].parameter_count);
            WrittenVariableType now =
                written_variable_type(declaration, first, parameters.size());
            if (before != now && before != WrittenVariableType::Other &&
                now != WrittenVariableType::Other)
                return ill_formed(n,
                                  "a variable template is redeclared with "
                                  "another type",
                                  "basic.link");
        }
        return not_supported_because(
            n, "temp.pre",
            "a variable template whose name is already declared in the scope");
    }
    /* [temp.local]/6: "A template-parameter shall not have the same name
       as the template name." (clang's error) */
    for (uint32_t i = 0; i < parameters.size(); i++)
        if (entity_table[template_parameter_entities[first + i]].name == name)
            return not_supported_because(
                n, "temp.local",
                "a template parameter with the variable template's name");
    FunctionTemplate record =
        new_template(name, outer, n, index, first, parameters.size());
    has_definition = has_definition || has_init;
    entity_table[record.entity].defined = has_definition;
    entity_table[record.entity].constexpr_ = s.constexpr_;
    /* [basic.link]/3.1: a variable template declared static has internal
       linkage */
    if (s.static_ && !is_class_entity(outer))
        entity_table[record.entity].linkage_of_name = Entity::Linkage::Internal;
    if (has_definition)
        record.definition = declaration;
    record.declarator = declaration;
    record.is_variable = true;
    hold_template_name(record, name, outer);
    return AnalysisResult::WellFormed;
}

SemanticAnalysis::WrittenVariableType
SemanticAnalysis::written_variable_type(SyntaxRef d, uint32_t first,
                                        uint32_t count)
{
    uint32_t skip = attributes_without_effect_before(d);
    DeclarationTail tail(d, skip);
    SyntaxElement declarator = tail.second;
    if (declarator.is(SyntaxKind::InitDeclarator) && declarator.size())
        declarator = first_element(declarator.elements());
    if (!tail.first.is(SyntaxKind::DeclSpecifierSeq) ||
        !declarator.is_identifier())
        return WrittenVariableType::Other;
    uint32_t keywords = 0, parameters = 0;
    for (SyntaxElement x : tail.first.elements()) {
        if (!x.is_token())
            return WrittenVariableType::Other;
        const Token &t = tokens[x.token()];
        if (t.kind == TokenKind::Keyword) {
            StandardKeyword k = syntax_parser.keyword_of(t);
            if (k == StandardKeyword::Extern || k == StandardKeyword::Static ||
                k == StandardKeyword::Inline || k == StandardKeyword::Const ||
                k == StandardKeyword::Volatile ||
                k == StandardKeyword::Constexpr)
                continue;
            if (!is_simple_type_keyword(k))
                return WrittenVariableType::Other;
            keywords++;
            continue;
        }
        if (t.kind != TokenKind::Identifier)
            return WrittenVariableType::Other;
        bool parameter = false;
        for (uint32_t i = 0; i < count; i++)
            if (Optional<sema::Declared> e =
                    template_parameter_entities[first + i];
                e && entity_table[e].name == tokens.identifier(x.token()))
                parameter = true;
        if (!parameter)
            return WrittenVariableType::Other;
        parameters++;
    }
    if (parameters == 1 && keywords == 0)
        return WrittenVariableType::Parameter;
    if (parameters == 0 && keywords > 0)
        return WrittenVariableType::Keywords;
    return WrittenVariableType::Other;
}

bool SemanticAnalysis::declared_type_text_matches(SyntaxRef a, SyntaxRef b)
{
    auto next = [&](TokenIndex t, TokenIndex end) {
        while (t < end && tokens[t].kind == TokenKind::Keyword &&
               syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Extern)
            t++;
        return t;
    };
    TokenIndex x = first_element(
                       a.elements(attributes_without_effect_before(a)))
                       .first_token(),
               y = first_element(
                       b.elements(attributes_without_effect_before(b)))
                       .first_token();
    TokenIndex xe = a.end_token(), ye = b.end_token();
    auto ends = [&](TokenIndex t) {
        if (tokens[t].kind != TokenKind::OperatorOrPunctuator)
            return false;
        PreprocessingOpOrPunc p =
            preprocessing_op_or_punc_primary(tokens[t].op_or_punc);
        return p == PreprocessingOpOrPunc::Semicolon ||
               p == PreprocessingOpOrPunc::Equal ||
               p == PreprocessingOpOrPunc::LeftBrace;
    };
    /* (past the declarator-id, its array suffixes are the type's too) */
    bool past_id = false;
    for (;;) {
        x = next(x, xe);
        y = next(y, ye);
        if (x >= xe || y >= ye)
            return false;
        if (past_id && ends(x) && ends(y))
            return true;
        bool xi = tokens[x].kind == TokenKind::Identifier;
        bool yi = tokens[y].kind == TokenKind::Identifier;
        if (!same_token_spelling(x, y))
            return false;
        /* (the declarator-id: the type is all before it) */
        if (xi && yi && x + 1 < xe && y + 1 < ye &&
            ends(x + 1) == ends(y + 1) &&
            tokens[x + 1].kind == TokenKind::OperatorOrPunctuator &&
            (preprocessing_op_or_punc_primary(tokens[x + 1].op_or_punc) ==
                 PreprocessingOpOrPunc::Semicolon ||
             preprocessing_op_or_punc_primary(tokens[x + 1].op_or_punc) ==
                 PreprocessingOpOrPunc::Equal ||
             preprocessing_op_or_punc_primary(tokens[x + 1].op_or_punc) ==
                 PreprocessingOpOrPunc::LeftBrace ||
             preprocessing_op_or_punc_primary(tokens[x + 1].op_or_punc) ==
                 PreprocessingOpOrPunc::LeftParenthesis))
            return true;
        if (xi && yi && x + 1 < xe &&
            tokens[x + 1].kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(tokens[x + 1].op_or_punc) ==
                PreprocessingOpOrPunc::LeftBracket)
            past_id = true;
        x++;
        y++;
    }
}

/*
 * [temp.inst]/7: "Unless a variable template specialization is a declared
 * specialization, the variable template specialization is implicitly
 * instantiated when it is referenced in a context that requires a
 * variable definition to exist or if the existence of the definition
 * affects the semantics of the program."  Here at any use: the template's
 * simple-declaration analysed again where each template-parameter's name
 * is its argument, the variable made in the template's namespace without
 * binding its name (declare_variable_specialization); inline, [impl.clang] as
 * clang makes an implicit instantiation (linkonce_odr).
 */
AnalysisResult SemanticAnalysis::variable_template_id(SyntaxRef n,
                                                      ExpressionMeaning &m)
{
    LookupResult x;
    Optional<sema::Declared> named;
    if (!template_id_name(n, x, named))
        return not_supported_because(
            n, "temp.names",
            "a variable template-id whose template name is not resolved");
    if (TemplateRef ct = concept_of(named))
        if (!x.ambiguous)
            return concept_id(n, ct, m);
    TemplateRef vt = variable_template_of(named);
    if (!vt && !x.ambiguous) {
        TemplateRef ft = function_template_of(x.unknown_entity);
        /* a static member template of the enclosing class named without
           its class (Highway's &CallClosure<Closure>) */
        sema::Scope of;
        if (!ft && x.unknown_entity)
            of = entity_table[x.unknown_entity].enclosing;
        if (!of.is_global() &&
            entity_table[of].kind == Entity::Kind::ClassType) {
            TemplateRef found = function_template_of(x.unknown_entity, true);
            if (found && !entity_table[function_templates[found].entity]
                              .nonstatic_member)
                ft = found;
        }
        if (ft)
            return function_template_id_value(n, ft, m);
        /* [expr.prim.id]/2 with [class.mfct.non-static]/2: an unqualified
           template-id of a class's non-static member functions alone, not
           called, is this->name<...>, which [expr.ref]/6.3.2 allows only
           before a call */
        bool all_nonstatic =
            n.simple_template_id() && nonstatic_member_templates_alone(named);
        if (all_nonstatic && entity_table[named].kind == Entity::Kind::Function)
            for (sema::Declared o : overloads_of(index_of(named)))
                all_nonstatic =
                    all_nonstatic && entity_table[o].nonstatic_member;
        if (all_nonstatic)
            return ill_formed(n,
                              "a non-static member function named by a class "
                              "member access can be used only as the "
                              "left-hand operand of a member function call",
                              "expr.ref");
    }
    if (!vt || x.ambiguous)
        return not_supported_because(
            n, "temp.names",
            "an ambiguous template-id or one naming no variable template");
    return variable_template_id_of(n, vt, m);
}

AnalysisResult SemanticAnalysis::variable_template_id_of(SyntaxRef n,
                                                         TemplateRef vt,
                                                         ExpressionMeaning &m)
{
    OwnedArray<TemplateArgument> arguments;
    VTRY(r, template_id_arguments(n, vt, arguments));
    if (dependent_arguments(arguments))
        return not_supported_because(
            n, "temp.dep", "a variable template-id with dependent arguments");
    Optional<sema::Declared> e;
    VTRY_SET(
        r, instantiate_variable(n, vt, arguments.data(), arguments.size(), e));
    size_t uses_before = name_uses.size();
    r = named_entity(first_element(n.elements()).token(), e.value(), m);
    /* (clang's lookup of the name finds the template, no claim here) */
    name_uses.resize(uses_before);
    return r;
}

AnalysisResult SemanticAnalysis::instantiate_variable(
    SyntaxRef at, TemplateRef vt, const TemplateArgument *arguments,
    uint32_t count, Optional<sema::Declared> &e)
{
    e = {};
    const FunctionTemplate ft = function_templates[vt];
    if (count != ft.parameter_count)
        return not_supported_because(
            at, "temp.inst",
            "a variable template-id with a different number of arguments");
    if (uint32_t prior = find_instantiation(template_name_or_none(ft.entity),
                                            arguments, count)) {
        const InstantiationRecord &x =
            instantiations[InstantiationRef::from_number(prior)];
        /* (one whose initializer uses itself, or that failed) */
        /* [basic.scope.pdecl]/1: its name is declared before its
           initializer (type_id<T> = &type_id<T>): the declared type, which
           a placeholder would not have yet */
        bool in_own_initializer =
            x.specialization && x.defining && !x.defined &&
            entity_table[x.specialization].type.unqualified() &&
            !contains_placeholder(entity_table[x.specialization].type);
        if (!in_own_initializer && (!x.specialization || !x.defined))
            return not_supported_because(at, "temp.inst",
                                         "a variable template specialization "
                                         "used by itself or failed before");
        e = declared_or_none(x.specialization);
        /* [temp.inst]/7: one instantiated from the template's declaration
           before its definition (a static data member template's, outside
           its class) is defined by that definition */
        if (!entity_table[e].defined && entity_table[ft.entity].defined &&
            !x.explicit_specialization && !x.pattern &&
            ft.declarator.is(SyntaxKind::SimpleDeclaration))
            return define_variable_instantiation(at, ft, prior, e);
        return AnalysisResult::WellFormed;
    }
    /* [temp.names]/8: "When the template-name of a simple-template-id
       names a constrained non-function template ... the constraints of
       that template shall be satisfied" */
    if (template_head_constrained(ft.declaration)) {
        OwnedArray<TemplateArgument> values;
        for (const auto &argument : common::vspan(arguments, count))
            values.append(argument);
        bool satisfied = true;
        VTRY(s, template_constraints_satisfied(vt, values, satisfied));
        if (!satisfied && substituting)
            return AnalysisResult::IllFormed;
        if (!satisfied)
            return ill_formed(at,
                              "the template's constraints are not satisfied",
                              "temp.names");
    }
    if (instantiations_too_deep())
        return not_supported_because(
            at, "temp.inst",
            "variable template instantiations nested too deeply");
    /* [temp.class.spec.match] for variable templates: a partial
       specialization's declaration, its parameters the deduced arguments */
    uint32_t pattern = 0;
    OwnedArray<TemplateArgument> deduced;
    VTRY(matched,
         matching_specialization(at, vt, arguments, count, pattern, deduced));
    uint32_t index = record_instantiation(ft, arguments, count);
    FunctionTemplate definition = ft;
    if (pattern) {
        definition = function_templates[TemplateRef::from_number(pattern)];
        const sema::ScopeDeclaration bound =
            new_block_scope(declaring_scope(ft.entity));
        for (uint32_t i = 0; i < definition.parameter_count; i++)
            bind_template_argument(
                bound, template_parameters_of(definition)[i].value(),
                deduced[i]);
        instantiations.at_index(index).scope = bound;
        instantiations.at_index(index).pattern = pattern;
    }
    return define_variable_instantiation(at, definition, index + 1, e,
                                         pattern != 0);
}

/* [temp.inst]/7: the specialization's variable, from the template's
   declaration (or definition, once given) with its arguments bound */
AnalysisResult SemanticAnalysis::define_variable_instantiation(
    SyntaxRef at, FunctionTemplate definition, uint32_t number,
    Optional<sema::Declared> &e, bool partial)
{
    uint32_t index = number - 1;
    uint32_t pattern = 0;
    if (partial)
        pattern = instantiations.at_index(index).pattern;
    sema::Scope scope = instantiations.at_index(index).scope.value();
    InstantiationContext context;
    enter_instantiation(context, scope, definition.declaration);
    template_member_scope = scope;
    expanding = false;
    instantiating = 0;
    variable_instantiating = index + 1;
    instantiations.at_index(index).defining = true;
    /* (a partial specialization's declarator-id: its template-id) */
    declarator_template_id = pattern != 0;
    size_t refusals_before = unsupported.size();
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        /* (its placeholder type is deduced as a variable's) */
        ScopedValue<bool> of_specialization(specialization_declarator,
                                            pattern != 0);
        /* (the variable whose initializer asked for this instantiation is
           not the one a lambda in this one's initializer belongs to) */
        ScopedValue<Optional<sema::Variable>> deducing(
            deducing_variable, Optional<sema::Variable>{});
        ScopedValue<Optional<sema::Variable>> initializing(
            initializing_variable, Optional<sema::Variable>{});
        r = simple_declaration(definition.declarator);
    }
    declarator_template_id = false;
    instantiations.at_index(index).defining = false;
    leave_instantiation(context);
    /* an argument that makes the declaration ill-formed: [impl.clang] clang
       reports it at the template, with a note at the use */
    if (r != AnalysisResult::WellFormed ||
        !instantiations.at_index(index).specialization)
        return not_supported_since(
            at, "temp.inst", "a variable template instantiation that failed",
            refusals_before);
    instantiations.at_index(index).defined = true;
    e = declared_or_none(instantiations.at_index(index).specialization);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
