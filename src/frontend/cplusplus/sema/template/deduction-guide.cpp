/*
 * deduction-guide.cpp: [temp.deduct.guide] Deduction guides: a deduction-
 * guide's declaration and the class template argument deduction candidates it
 * makes ([over.match.class.deduct]).
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/* the parts of a deduction-guide: its template-name (the token before the
   parameters), its parameters-and-qualifiers and its simple-template-id */
struct GuideParts {
    TokenIndex name = 0;
    SyntaxRef parameters = 0, id = 0;
};

static GuideParts guide_parts_of(SyntaxRef guide)
{
    GuideParts p;
    OwnedArray<SyntaxElement> part;
    listed_elements(guide, part);
    for (uint32_t i = 0; i < guide.size(); i++) {
        SyntaxElement c = part[i];
        if (c.is(SyntaxKind::ParametersAndQualifiers)) {
            p.parameters = c;
            p.name = part[i - 1].token();
        } else if (c.is(SyntaxKind::SimpleTemplateId)) {
            p.id = c;
        }
    }
    return p;
}

/* [temp.deduct.guide]/1: "Deduction guides are used when a template-name
   appears as a type specifier for a deduced class type" */
AnalysisResult SemanticAnalysis::deduction_guide(DeductionGuide n)
{
    GuideParts g = guide_parts_of(n);
    TokenIndex name = g.name;
    SyntaxRef id = g.id;
    /* [temp.deduct.guide]/3: "The template-name shall be the same
       identifier as the template-name of the simple-template-id." */
    if (!id || tokens.identifier(id.first_token()) != tokens.identifier(name))
        return ill_formed_at_token(name,
                                   "the template-name shall be the same "
                                   "identifier as the template-name of the "
                                   "simple-template-id",
                                   "temp.deduct.guide");
    return AnalysisResult::WellFormed;
}

/*
 * [temp.deduct.guide]/1: "Deduction guides are not found by name lookup.
 * Instead, when overload resolution is performed to determine the
 * deduced type of a placeholder for a deduced class type
 * ([over.match.class.deduct]), all reachable deduction guides declared
 * for the class template are considered."  A guide with a template-head
 * is a function template of the guide's parameters returning the
 * simple-template-id's class, kept in function_templates with the class
 * template it is for and bound to no name; deduced_class's overload
 * resolution is among them.  A guide without a template-head, and the
 * implicit guides from the class template's constructors
 * ([over.match.class.deduct]/1.1), are not candidates yet.
 */
AnalysisResult SemanticAnalysis::deduction_guide(TemplateDeclaration t,
                                                 DeductionGuide n)
{
    VTRY(named, deduction_guide(n));
    /* a guide whose form is not analysed (a pack) is no
       candidate, as every guide was before: no refusal of its own, which
       would refuse the headers that only declare it */
    size_t unsupported_before = unsupported.size();
    ScopedValue in_outer(current_scope);
    AnalysisResult r = deduction_guide_candidate(t, n);
    if (r == AnalysisResult::Unsupported) {
        unsupported.resize(unsupported_before);
        return AnalysisResult::WellFormed;
    }
    return r;
}

AnalysisResult
SemanticAnalysis::deduction_guide_candidate(TemplateDeclaration t,
                                            DeductionGuide n)
{
    EntityIndex outer = current_scope;
    LookupResult x = lookup_unqualified(
        tokens.identifier(guide_parts_of(n).name), LookupFilter::Any);
    TemplateRef ct = class_template_of(x.unknown_entity);
    /* a template-name of a class template, which the guide's simple-template-id
       names too ([temp.deduct.guide]/3) */
    if (!ct || function_templates[ct].is_alias)
        return not_supported_because(
            t, "temp.deduct.guide",
            "a deduction guide for a name that is no class template");
    OwnedArray<SyntaxRef> parameters;
    VTRY(head, template_head_parameters(t, parameters, true, true, true, true));
    /* [temp.pre]/1, [temp.constr.decl]: a guide template's requires-clause
       is checked as any function template's, with its candidates */
    uint32_t index = 0, first = 0;
    EntityIndex scope = 0;
    VTRY(declared, template_parameter_scope(t, parameters, outer, 0, index,
                                            scope, first));
    QualifiedType type;
    AnalysisResult r = with_value(
        current_scope, scope, [&] { return deduction_guide_type(n, type); });
    if (r != AnalysisResult::WellFormed)
        return r;
    if (index != function_templates.size()) {
        index = function_templates.size();
        for (auto &parameter :
             template_parameter_entities.run(first, parameters.size())) {
            EntityIndex e = parameter;
            if (entity_table[e].kind != Entity::Kind::TemplateEntity)
                entity_table[e].template_record = TemplateRef::at(index);
        }
    }
    FunctionTemplate record =
        new_template(tokens.identifier(guide_parts_of(n).name), outer, t, index,
                     first, parameters.size());
    record.declarator = n;
    record.guide_of = ct;
    entity_table[record.entity].type = type;
    if (!is_namespace(outer))
        entity_table[record.entity].inline_ = true;
    function_templates.append(record);
    return AnalysisResult::WellFormed;
}

/*
 * [temp.deduct.guide]/1: a deduction-guide is a declaration; with no
 * template-head it has no template parameter: a non-template function of the
 * guide's parameters returning the class named, a candidate of deduced_class
 * like a guide template (parameter_count 0), kept the same way.  A form not
 * analysed makes no candidate and no refusal, as for a guide template.
 */
AnalysisResult SemanticAnalysis::plain_deduction_guide(DeductionGuide n)
{
    VTRY(named, deduction_guide(n));
    size_t unsupported_before = unsupported.size();
    EntityIndex outer = current_scope;
    ScopedValue in_outer(current_scope);
    AnalysisResult r = AnalysisResult::WellFormed;
    LookupResult x = lookup_unqualified(
        tokens.identifier(guide_parts_of(n).name), LookupFilter::Any);
    TemplateRef ct = class_template_of(x.unknown_entity);
    if (ct && !function_templates[ct].is_alias) {
        OwnedArray<SyntaxRef> parameters;
        uint32_t index = 0, first = 0;
        EntityIndex scope = 0;
        r = template_parameter_scope(n, parameters, outer, 0, index, scope,
                                     first);
        QualifiedType type;
        if (r == AnalysisResult::WellFormed)
            r = with_value(current_scope, scope,
                           [&] { return deduction_guide_type(n, type); });
        if (r == AnalysisResult::WellFormed) {
            if (index != function_templates.size())
                index = function_templates.size();
            FunctionTemplate record =
                new_template(tokens.identifier(guide_parts_of(n).name), outer,
                             n, index, first, 0);
            record.declarator = n;
            record.guide_of = ct;
            entity_table[record.entity].type = type;
            if (!is_namespace(outer))
                entity_table[record.entity].inline_ = true;
            function_templates.append(record);
        }
    }
    if (r == AnalysisResult::Unsupported) {
        unsupported.resize(unsupported_before);
        return AnalysisResult::WellFormed;
    }
    return r;
}

AnalysisResult SemanticAnalysis::deduction_guide_type(SyntaxRef guide,
                                                      QualifiedType &type)
{
    GuideParts g = guide_parts_of(guide);
    TypeIndex returned = 0;
    VTRY(r, template_type(g.id, 0, false, returned));
    type = QualifiedType::make(returned, cv_none);
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    function_parameters.clear();
    return function(g.parameters, type);
}

/*
 * [over.match.class.deduct]/1.1: "For each constructor of the primary class
 * template designated by the template-name, if the template is defined, a
 * function template with the following properties is a guide: The template
 * parameters are the template parameters of C followed by the template
 * parameters (including default template arguments) of the constructor, if
 * any.  The types of the function parameters are those of the constructor.
 * The return type is the simple-template-id naming the template C with its
 * own template parameters as arguments."  Each is kept in function_templates
 * as a deduction guide's record (implicit_guide: its declarator the
 * constructor's parameters-and-qualifiers), once per class template.  A
 * constructor whose parameters are not analysed in the guide's scope (the
 * injected-class-name of the copy constructor) makes no guide.  The class
 * template's template template-parameters make none.
 */
void SemanticAnalysis::implicit_deduction_guides(TemplateRef ct)
{
    FunctionTemplate &rec = function_templates[ct];
    if (rec.guides_made)
        return;
    rec.guides_made = true;
    const FunctionTemplate c = rec;
    if (!c.definition || !c.definition.is(SyntaxKind::ClassSpecifier))
        return;
    for (uint32_t i = 0; i < c.parameter_count; i++)
        if (entity_table[template_parameters_of(c)[i]].kind ==
            Entity::Kind::TemplateEntity)
            return;
    auto members = c.definition.class_specifier().member_specification();
    for (SyntaxElement mem : members.elements()) {
        size_t unsupported_before = unsupported.size();
        ScopedValue in_scope(current_scope);
        ScopedValue in_class(defining_class);
        Qualifiers saved_cv = function_cv;
        RefQualifier saved_ref = function_ref;
        OwnedArray<ParameterMeaning> saved_params =
            static_cast<OwnedArray<ParameterMeaning> &&>(function_parameters);
        {
            DiagnosticsSuppressedIf hush(diagnostics, true);
            (void)implicit_guide_member(ct, mem);
        }
        function_cv = saved_cv;
        function_ref = saved_ref;
        function_parameters =
            static_cast<OwnedArray<ParameterMeaning> &&>(saved_params);
        unsupported.resize(unsupported_before);
    }
}

/*
 * [over.match.class.deduct]/1.1: a guide's parameter types may name the
 * member types of the primary template (value_type): the primary's
 * alias-declarations and typedefs, analysed in the guide's scope.
 */
void SemanticAnalysis::bind_guide_member_types(SyntaxRef definition,
                                               EntityIndex scope)
{
    for (SyntaxElement m :
         definition.class_specifier().member_specification().elements()) {
        if (AliasDeclaration ad = m.alias_declaration()) {
            size_t u = unsupported.size();
            (void)alias_declaration(ad);
            unsupported.resize(u);
        } else if (m.is(SyntaxKind::MemberDeclaration) && m.size() >= 2 &&
                   first_element(m.elements())
                       .is(SyntaxKind::DeclSpecifierSeq) &&
                   syntax_parser.keyword_of(
                       tokens[first_element(m.elements()).first_token()]) ==
                       StandardKeyword::Typedef) {
            /* typedef T name; the declarator alone, or in a list of one */
            SyntaxElement declared_name = first_element(m.elements(1));
            if (declared_name.is(SyntaxKind::MemberDeclaratorList) &&
                declared_name.size() == 1)
                declared_name = first_element(declared_name.elements());
            if (!declared_name.is_token() ||
                tokens[declared_name.token()].kind != TokenKind::Identifier)
                continue;
            size_t u = unsupported.size();
            Specified ds;
            if (decl_specifier_seq(first_element(m.elements()), ds, false) ==
                    AnalysisResult::WellFormed &&
                ds.typedef_ && ds.type.unqualified()) {
                uint32_t td_name = tokens.identifier(declared_name.token());
                EntityIndex td = entity_table.make(Entity::Kind::TypedefName,
                                                   td_name, scope);
                entity_table[td].type = ds.type;
                entity_table[td].defined = true;
                entity_table.bind(scope, td_name, td);
            }
            unsupported.resize(u);
        }
    }
}

AnalysisResult SemanticAnalysis::implicit_guide_member(TemplateRef ct,
                                                       SyntaxElement mem)
{
    const FunctionTemplate c = function_templates[ct];
    uint32_t class_name = entity_table[c.entity].name;
    OwnedArray<SyntaxRef> parameters;
    for (const auto &parameter_node :
         template_parameter_nodes.run(c.first_parameter, c.parameter_count))
        parameters.append(parameter_node);
    SyntaxElement decl = mem;
    if (mem.is(SyntaxKind::TemplateDeclaration)) {
        if (mem.size() != 2 ||
            !first_element(mem.elements()).is(SyntaxKind::TemplateHead))
            return AnalysisResult::Unsupported;
        OwnedArray<SyntaxRef> own;
        if (!template_head_list(first_element(mem.elements()), own))
            return AnalysisResult::Unsupported;
        for (SyntaxRef p : own)
            parameters.append(p);
        decl = first_element(mem.elements(1));
    }
    if (!decl.is(SyntaxKind::FunctionDefinition, SyntaxKind::MemberDeclaration))
        return AnalysisResult::Unsupported;
    /* [over.match.class.deduct]/1.1: a guide has its constructor's
       associated constraints, which an implicit guide's record does not
       keep: no guide from a constrained constructor template only
       declared, rather than one that is viable regardless */
    if (mem.is(SyntaxKind::TemplateDeclaration) &&
        decl.is(SyntaxKind::MemberDeclaration) && head_constraint(mem))
        return AnalysisResult::Unsupported;
    uint32_t at = leading_gnu_attributes(decl);
    /* the specifiers or the declarator at the cursor */
    SyntaxElement here;
    if (at < decl.size())
        here = first_element(decl.elements(at));
    bool is_explicit = false, is_conditional = false;
    if (at < decl.size() && here.is(SyntaxKind::DeclSpecifierSeq)) {
        for (TokenIndex t = here.first_token(); t < here.end_token(); t++)
            if (SyntaxElement::from_token(t).is(StandardKeyword::Explicit)) {
                is_explicit = true;
                if (t + 1 < here.end_token() &&
                    SyntaxElement::from_token(t + 1).is(
                        PreprocessingOpOrPunc::LeftParenthesis))
                    is_conditional = true;
            }
        at++;
    }
    if (at >= decl.size())
        return AnalysisResult::Unsupported;
    DeclaratorParts ctor(first_element(decl.elements(at)));
    if (!ctor.direct || !ctor.id.is_identifier() ||
        tokens.identifier(ctor.id.token()) != class_name || !ctor.parameters())
        return AnalysisResult::Unsupported;
    /* [dcl.fct]/22: an abbreviated constructor template's invented
       template-parameters follow */
    size_t written = parameters.size();
    if (!abbreviated_clause(SyntaxElement(ctor.parameters()), parameters))
        return AnalysisResult::Unsupported;
    bool abbreviated = parameters.size() != written;
    EntityIndex outer = entity_table[c.entity].enclosing;
    uint32_t index = 0, first = 0;
    EntityIndex scope = 0;
    VTRY(declared, template_parameter_scope(c.declaration, parameters, outer, 0,
                                            index, scope, first));
    /* the return type: the class template with its own parameters */
    OwnedArray<TemplateArgument> own_arguments;
    for (auto [i, parameter] :
         enumerate(template_parameter_entities.run(first, c.parameter_count))) {
        EntityIndex pe = parameter;
        TemplateArgument a;
        if (template_parameter_is_pack(first + i)) {
            /* [temp.dep.type]/3: a pack's is its expansion */
            a.kind = TemplateArgument::KindT::Pack;
            a.template_entity = pe;
            a.value = entity_table[pe].value;
            a.count = UINT32_MAX;
            a = make_pack({&a, 1});
        } else if (entity_table[pe].kind == Entity::Kind::TypedefName) {
            a.kind = TemplateArgument::KindT::Type;
            a.type = entity_table[pe].type;
        } else {
            a.kind = TemplateArgument::KindT::Value;
            a.type = entity_table[pe].type;
            a.template_entity = pe;
            a.value = i;
        }
        own_arguments.append(a);
    }
    QualifiedType type = QualifiedType::make(
        dependent_specialization(c.entity, own_arguments), cv_none);
    current_scope = scope;
    defining_class = 0;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    function_parameters.clear();
    bind_guide_member_types(c.definition, scope);
    /* (without its exception specification, as implicit_guide_type) */
    forming_guide_type = true;
    AnalysisResult typed = function(ctor.parameters(), type);
    forming_guide_type = false;
    if (typed != AnalysisResult::WellFormed)
        return typed;
    if (index != function_templates.size()) {
        index = function_templates.size();
        for (auto &parameter :
             template_parameter_entities.run(first, parameters.size())) {
            EntityIndex e = parameter;
            if (entity_table[e].kind != Entity::Kind::TemplateEntity)
                entity_table[e].template_record = TemplateRef::at(index);
        }
    }
    FunctionTemplate record = new_template(class_name, outer, c.declaration,
                                           index, first, parameters.size());
    record.declarator = ctor.parameters();
    record.guide_of = ct;
    record.implicit_guide = true;
    record.explicit_guide = is_explicit;
    record.explicit_conditional = is_conditional;
    record.guide_constructor = mem;
    record.guide_of_template =
        mem.is(SyntaxKind::TemplateDeclaration) || abbreviated;
    entity_table[record.entity].type = type;
    if (!is_namespace(outer))
        entity_table[record.entity].inline_ = true;
    function_templates.append(record);
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::implicit_guide_type(const FunctionTemplate &ft,
                                      const TemplateArgument *arguments,
                                      SyntaxRef at, QualifiedType &type)
{
    TemplateRef ct = ft.guide_of;
    EntityIndex c = 0;
    /* [temp.deduct]/8: before the class is instantiated, which declares the
       constructor too and where the same failure would be an error */
    if (guide_parameter_names_no_member(ft, arguments))
        return ill_formed(at,
                          "a parameter type of the deduction guide names no "
                          "member type of its template argument",
                          "temp.deduct");
    const uint32_t count = function_templates[ct].parameter_count;
    /* (nor is the class instantiated for a guide whose own parameters do
       not take the argument: A(T [10]) for a function type T) */
    bool compound = false;
    for (const TemplateArgument &a : CheckedSpan(arguments, count)) {
        if (a.kind != TemplateArgument::KindT::Type)
            continue;
        Type::Kind k = type_table[a.type.unqualified()].kind;
        compound |= k == Type::Kind::Function || k == Type::Kind::Array;
    }
    if (compound) {
        size_t unsupported_before = unsupported.size();
        QualifiedType probe = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        function_parameters.clear();
        forming_guide_type = true;
        AnalysisResult formed = function(ft.declarator, probe);
        forming_guide_type = false;
        if (formed == AnalysisResult::IllFormed)
            return formed;
        unsupported.resize(unsupported_before);
    }
    VTRY(r, instantiate_class(at, ct, arguments, count, c));
    type = entity_table[c].type;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    function_parameters.clear();
    ScopedValue saved_scope(current_scope);
    /* [over.match.class.deduct]/1.1: the guide is the primary template's
       constructor.  For arguments that choose an explicit or partial
       specialization, that class declares none of the primary's names: the
       guide's own parameter scope stays */
    uint32_t made_by = entity_table[c].instantiation.number();
    bool from_primary =
        !made_by ||
        !instantiations[InstantiationRef::from_number(made_by)].pattern;
    if (!ft.guide_of_template && from_primary)
        current_scope = c;
    else if (!from_primary)
        bind_guide_member_types(function_templates[ft.guide_of].definition,
                                current_scope);
    /* [over.match.class.deduct]/1: a guide has its constructor's template
       parameters, parameter types and class, not its exception
       specification, which may name members of the class */
    forming_guide_type = true;
    AnalysisResult res = function(ft.declarator, type);
    forming_guide_type = false;
    return res;
}

/*
 * [temp.deduct]/8, /11.4: whether a parameter type of the implicit guide
 * writes typename P::name for a type parameter P whose argument has no
 * member name: not a class, or a complete class where the lookup finds
 * nothing.  (A default argument is no part of the guide's type.)
 */
bool SemanticAnalysis::guide_parameter_names_no_member(
    const FunctionTemplate &ft, const TemplateArgument *arguments)
{
    SyntaxElement list(ft.declarator);
    uint32_t depth = 0;
    bool in_default = false;
    for (TokenIndex t = list.first_token(); t + 3 < list.end_token(); t++) {
        const Token &x = tokens[t];
        if (x.kind == TokenKind::OperatorOrPunctuator) {
            PreprocessingOpOrPunc op =
                preprocessing_op_or_punc_primary(x.op_or_punc);
            if (op == PreprocessingOpOrPunc::LeftParenthesis)
                depth++;
            else if (op == PreprocessingOpOrPunc::RightParenthesis)
                depth--;
            else if (op == PreprocessingOpOrPunc::Equal && depth == 1)
                in_default = true;
            else if (op == PreprocessingOpOrPunc::Comma && depth == 1)
                in_default = false;
            continue;
        }
        if (in_default ||
            syntax_parser.keyword_of(x) != StandardKeyword::Typename ||
            tokens[t + 1].kind != TokenKind::Identifier ||
            tokens[t + 2].kind != TokenKind::OperatorOrPunctuator ||
            preprocessing_op_or_punc_primary(tokens[t + 2].op_or_punc) !=
                PreprocessingOpOrPunc::ColonColon ||
            tokens[t + 3].kind != TokenKind::Identifier)
            continue;
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            EntityIndex p = template_parameters_of(ft)[i];
            if (entity_table[p].name != tokens.identifier(t + 1) ||
                arguments[i].kind != TemplateArgument::KindT::Type)
                continue;
            const struct Type &a = type_table[arguments[i].type.unqualified()];
            if (a.kind == Type::Kind::Fundamental ||
                a.kind == Type::Kind::Pointer)
                return true;
            if (a.kind != Type::Kind::ClassType ||
                !entity_table[a.entity].defined)
                continue;
            LookupResult found = lookup_qualified(
                a.entity, tokens.identifier(t + 3), LookupFilter::Any);
            if (!found.entity && !found.unknown_entity && !found.ambiguous)
                return true;
        }
    }
    return false;
}

} // namespace cplusplus
