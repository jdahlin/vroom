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

template_ref semantic_analysis::variable_template_of(entity_index e) const
{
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
analysis_result
semantic_analysis::variable_template_definition(SyntaxRef n,
                                                SyntaxRef declaration)
{
    entity_index outer = current_scope;
    OwnedArray<SyntaxRef> parameters;
    VTRY(r, template_head_parameters(n, parameters, true, false, false, true));
    uint32_t skip = attributes_without_effect_before(declaration);
    auto item = declaration[skip + 1];
    if (item.is(syntax_kind::member_declarator_list) && item.size() == 1)
        item = item[0];
    bool has_init = false, has_definition = false;
    SyntaxElement decl_part = item;
    if (item.is(syntax_kind::init_declarator, syntax_kind::member_declarator)) {
        if (item.size() != 2 || item[1].is(syntax_kind::requires_clause))
            return not_supported_because(n, "temp.pre",
                                         "a variable template declarator with "
                                         "a requires-clause or extra parts");
        decl_part = item[0];
        has_init = true;
    } else if (declaration.is(syntax_kind::simple_declaration)) {
        /* (no initializer: the declaration is a definition) */
        has_definition = true;
    } else if (!declaration.is(syntax_kind::member_declaration)) {
        return not_supported_because(
            n, "temp.pre", "a variable template in this kind of declaration");
    }
    /* (the name is not known before the declarator: the template-parameters
       are checked against it below) */
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, 0, index, scope,
                                         first));
    if (default_missing_after_one(parameters))
        return not_supported_because(n, "temp.param",
                                     "a variable template parameter with no "
                                     "default after a defaulted one");
    entity_index saved_scope = current_scope;
    Qualifiers saved_cv = function_cv;
    RefQualifier saved_ref = function_ref;
    current_scope = scope;
    scoped_value<entity_index> member_scope(template_member_scope, scope);
    /* [class.access]/6, /7: the decl-specifier-seq and the qualified
       declarator-id of a member's definition outside its class (A::B<T>::m,
       with a private B) have the access of the class (the plain names
       before the first template-id) */
    entity_index declarator_context = declarator_access_class(declaration);
    if (!declarator_context)
        declarator_context = access_class;
    scoped_value<entity_index> declarator_access(access_class,
                                                 declarator_context);
    Specified s;
    DeclaratorMeaning m;
    /* [dcl.spec.auto]/4: a placeholder in a variable template's
       declaration with an initializer; deduced in each specialization */
    placeholder_allowed = has_init;
    r = decl_specifier_seq(declaration[skip], s, false);
    placeholder_allowed = false;
    qualified_type type = s.type;
    if (r == analysis_result::WellFormed) {
        function_cv = cv_none;
        function_ref = RefQualifier::none;
        r = declarator(declaration, decl_part, type, m);
        if (r == analysis_result::WellFormed)
            r = misplaced_function_qualifiers(declaration, type, false);
    }
    current_scope = saved_scope;
    function_cv = saved_cv;
    function_ref = saved_ref;
    if (r != analysis_result::WellFormed)
        return r;
    if (!m.has_id || m.qualified_namespace || !s.has_type || s.typedef_ ||
        s.extern_ || s.declares_enumeration ||
        (s.gnu_flags.without(GnuFlag::DefaultVisibility)) || s.aligned ||
        m.operator_function || m.literal_operator ||
        type_table[type.unqualified()].kind == type::Kind::Function ||
        type_table[type.unqualified()].kind == type::Kind::none)
        return not_supported_because(n, "temp.pre",
                                     "a variable template declaration with "
                                     "specifiers or a type not handled");
    for (SyntaxElement k : declaration[skip].elements()) {
        if (k.is(syntax_kind::class_specifier,
                 syntax_kind::elaborated_type_specifier,
                 syntax_kind::enum_specifier))
            return not_supported_because(n, "temp.pre",
                                         "a variable template whose specifiers "
                                         "declare a class or enumeration");
    }
    uint32_t name = tokens.identifier(m.id);
    /* [temp.mem]/1: out-of-class definition of a static data member template */
    if (m.qualifier) {
        if (!has_init ||
            entity_table[m.qualifier].kind != entity::Kind::ClassType)
            return not_supported_because(n, "temp.pre",
                                         "a qualified variable template other "
                                         "than a static member definition");
        entity_index prior = entity_table.find(m.qualifier, name);
        template_ref vt = variable_template_of(prior);
        if (!vt || function_templates[vt].definition ||
            function_templates[vt].parameter_count != parameters.size() ||
            !same_template_parameters(first,
                                      function_templates[vt].first_parameter,
                                      function_templates[vt].parameter_count))
            return not_supported_because(n, "temp.pre",
                                         "a static member template definition "
                                         "that matches no declaration");
        FunctionTemplate &record = function_templates[vt];
        VTRY(merged, merge_template_defaults(n, record.first_parameter, first,
                                             record.parameter_count, false));
        record.declaration = n;
        record.definition = declaration;
        record.declarator = declaration;
        record.first_parameter = first;
        entity_table[record.entity].defined = true;
        return analysis_result::WellFormed;
    }
    if (entity_index prior = entity_table.find(outer, name)) {
        /* [basic.def.odr]: a second definition of a variable template.
           A redeclaration without one has no rules yet */
        template_ref vt = variable_template_of(prior);
        if (vt && function_templates[vt].definition &&
            (has_init || has_definition))
            return ill_formed(n, "a variable template is defined again",
                              "basic.def.odr");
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
    FunctionTemplate record = new_template(
        name, outer, n, index, first, static_cast<uint32_t>(parameters.size()));
    has_definition = has_definition || has_init;
    entity_table[record.entity].defined = has_definition;
    entity_table[record.entity].constexpr_ = s.constexpr_;
    if (has_definition)
        record.definition = declaration;
    record.declarator = declaration;
    record.is_variable = true;
    hold_template_name(record, name, outer);
    return analysis_result::WellFormed;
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
analysis_result semantic_analysis::variable_template_id(SyntaxRef n,
                                                        ExpressionMeaning &m)
{
    LookupResult x;
    entity_index named = 0;
    if (!template_id_name(n, x, named))
        return not_supported_because(
            n, "temp.names",
            "a variable template-id whose template name is not resolved");
    if (template_ref ct = concept_of(named))
        if (!x.ambiguous)
            return concept_id(n, ct, m);
    template_ref vt = variable_template_of(named);
    if (!vt && !x.ambiguous) {
        template_ref ft = function_template_of(x.unknown_entity);
        /* a static member template of the enclosing class named without
           its class (Highway's &CallClosure<Closure>) */
        entity_index of = 0;
        if (!ft && x.unknown_entity)
            of = entity_table[x.unknown_entity].enclosing;
        if (of && entity_table[of].kind == entity::Kind::ClassType) {
            template_ref found = function_template_of(x.unknown_entity, true);
            if (found && !entity_table[function_templates[found].entity]
                              .nonstatic_member)
                ft = found;
        }
        if (ft)
            return function_template_id_value(n, ft, m);
    }
    if (!vt || x.ambiguous)
        return not_supported_because(
            n, "temp.names",
            "an ambiguous template-id or one naming no variable template");
    return variable_template_id_of(n, vt, m);
}

analysis_result semantic_analysis::variable_template_id_of(SyntaxRef n,
                                                           template_ref vt,
                                                           ExpressionMeaning &m)
{
    OwnedArray<TemplateArgument> arguments;
    VTRY(r, template_id_arguments(n, vt, arguments));
    if (dependent_arguments(arguments))
        return not_supported_because(
            n, "temp.dep", "a variable template-id with dependent arguments");
    entity_index e = 0;
    VTRY_SET(r,
             instantiate_variable(n, vt, arguments.data(),
                                  static_cast<uint32_t>(arguments.size()), e));
    size_t uses_before = name_uses.size();
    r = named_entity(n[0].token(), e, m);
    /* (clang's lookup of the name finds the template, no claim here) */
    name_uses.resize(uses_before);
    return r;
}

analysis_result
semantic_analysis::instantiate_variable(SyntaxRef at, template_ref vt,
                                        const TemplateArgument *arguments,
                                        uint32_t count, entity_index &e)
{
    e = 0;
    const FunctionTemplate ft = function_templates[vt];
    if (count != ft.parameter_count)
        return not_supported_because(
            at, "temp.inst",
            "a variable template-id with a different number of arguments");
    if (uint32_t prior = find_instantiation(ft.entity, arguments, count)) {
        const InstantiationRecord &x =
            instantiations[InstantiationRef::from_number(prior)];
        /* (one whose initializer uses itself, or that failed) */
        if (!x.specialization || !x.defined)
            return not_supported_because(at, "temp.inst",
                                         "a variable template specialization "
                                         "used by itself or failed before");
        e = x.specialization;
        return analysis_result::WellFormed;
    }
    /* [temp.names]/8: "When the template-name of a simple-template-id
       names a constrained non-function template ... the constraints of
       that template shall be satisfied" */
    if (template_head_constrained(ft.declaration)) {
        OwnedArray<TemplateArgument> values;
        for (auto &argument : common::vspan(arguments, count))
            values.append(argument);
        bool satisfied = true;
        VTRY(s, template_constraints_satisfied(vt, values, satisfied));
        if (!satisfied && substituting)
            return analysis_result::ill_formed;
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
        definition = function_templates[template_ref::from_number(pattern)];
        entity_index bound = entity_table.make(
            entity::Kind::BlockScope, 0, entity_table[ft.entity].enclosing);
        for (uint32_t i = 0; i < definition.parameter_count; i++)
            bind_template_argument(
                bound,
                template_parameter_entities[definition.first_parameter + i],
                deduced[i]);
        instantiations.at_index(index).scope = bound;
        instantiations.at_index(index).pattern = pattern;
    }
    entity_index scope = instantiations.at_index(index).scope;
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
    analysis_result r = analysis_result::WellFormed;
    {
        /* (its placeholder type is deduced as a variable's) */
        scoped_value<bool> of_specialization(specialization_declarator,
                                             pattern != 0);
        r = simple_declaration(definition.declarator);
    }
    declarator_template_id = false;
    instantiations.at_index(index).defining = false;
    leave_instantiation(context);
    /* an argument that makes the declaration ill-formed: [impl.clang] clang
       reports it at the template, with a note at the use */
    if (r != analysis_result::WellFormed ||
        !instantiations.at_index(index).specialization)
        return not_supported_since(
            at, "temp.inst", "a variable template instantiation that failed",
            refusals_before);
    instantiations.at_index(index).defined = true;
    e = instantiations.at_index(index).specialization;
    return analysis_result::WellFormed;
}

} // namespace cplusplus
