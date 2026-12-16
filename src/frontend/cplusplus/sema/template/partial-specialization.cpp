/*
 * partial-specialization.cpp: [temp.class.spec] Partial specializations: their
 * declarations (of class and variable templates), and [temp.class.spec.match]
 * which one a specialization uses.
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/*
 * [temp.class.spec]/1 (with [temp.pre]/1's
 * variable templates): template<class T> const bool v<T, void_t<T&>> =
 * true;: a partial specialization of a variable template, recorded as a
 * class template's is (class_specialization_definition): its arguments in
 * terms of its parameters, which instantiate_variable matches
 * (matching_specialization) and whose declaration it analyses with the
 * deduced arguments.
 */
/* [basic.def]/2: whether the declaration is extern, so none of the
   variable's definition when it has no initializer */
static bool declared_extern(SyntaxRef declaration)
{
    for (auto child : declaration.elements()) {
        if (child.is(StandardKeyword::Extern))
            return true;
        if (child.is(SyntaxKind::DeclSpecifierSeq))
            for (auto specifier : child.elements())
                if (specifier.is(StandardKeyword::Extern))
                    return true;
    }
    return false;
}

/* two decl-specifier-seqs of the same tokens, extern aside */
bool SemanticAnalysis::same_specifiers_but_extern(SyntaxRef a, SyntaxRef b)
{
    auto next = [&](TokenIndex t, TokenIndex end) {
        while (t < end && tokens[t].kind == TokenKind::Keyword &&
               syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Extern)
            t++;
        return t;
    };
    TokenIndex x = next(a.first_token(), a.end_token());
    TokenIndex y = next(b.first_token(), b.end_token());
    while (x < a.end_token() && y < b.end_token()) {
        OwnedBuffer first, second;
        tokens.spelling(x, first.get());
        tokens.spelling(y, second.get());
        if (first.size() != second.size() ||
            memcmp(first.data(), second.data(), first.size()))
            return false;
        x = next(x + 1, a.end_token());
        y = next(y + 1, b.end_token());
    }
    return x == a.end_token() && y == b.end_token();
}

/* whether two declarators open with the same ptr-operators and cv */
bool SemanticAnalysis::same_ptr_operators(SyntaxElement a, SyntaxElement b)
{
    TokenIndex x = a.first_token(), y = b.first_token();
    while (tokens[x].kind != TokenKind::Identifier &&
           tokens[y].kind != TokenKind::Identifier) {
        if (!same_token_spelling(x, y))
            return false;
        x++;
        y++;
    }
    return tokens[x].kind == tokens[y].kind;
}

/* a variable's declaration (simple-declaration or member-declaration) whose
   one declarator has a brace-or-equal-initializer */
bool SemanticAnalysis::declares_initializer(SyntaxRef declaration)
{
    for (auto child : declaration.elements()) {
        if (!child.is(SyntaxKind::InitDeclarator, SyntaxKind::MemberDeclarator,
                      SyntaxKind::MemberDeclaratorList))
            continue;
        SyntaxRef item = child;
        if (child.is(SyntaxKind::MemberDeclaratorList)) {
            if (child.size() != 1)
                return false;
            item = first_element(child.elements());
        }
        for (auto part : item.elements())
            if (part.is(SyntaxKind::BraceOrEqualInitializer))
                return true;
    }
    return false;
}

AnalysisResult SemanticAnalysis::variable_partial_specialization(
    SyntaxRef n, SyntaxRef declaration, SyntaxRef id, EntityIndex qualifier)
{
    EntityIndex outer = current_scope;
    /* [basic.lookup.qual]/3: what follows the qualified-id is looked up in
       the template's namespace */
    if (qualifier)
        outer = qualifier;
    OwnedArray<SyntaxRef> parameters;
    /* [temp.param]/14: a partial specialization's packs are deduced,
       wherever they are */
    VTRY(r, template_head_parameters(n, parameters, true, true, true, true));
    /* [temp.class.spec]/9: "The template parameter list of a
       specialization shall not contain default template argument values." */
    for (SyntaxRef parameter : parameters)
        if (template_parameter_has_default(parameter))
            return ill_formed(parameter,
                              "default template arguments may not be used in "
                              "partial specializations",
                              "temp.class.spec");
    LookupResult x;
    EntityIndex named = 0;
    if (qualifier) {
        SyntaxElement template_name = id.simple_template_id().template_name();
        if (!template_name)
            return not_supported_because(
                n, "temp.class.spec",
                "a qualified variable partial specialization with no "
                "template-name");
        if (is_namespace(qualifier))
            x = lookup_in_namespace(qualifier,
                                    tokens.identifier(template_name.token()),
                                    LookupFilter::Any);
        else
            x.entity = entity_table.find(
                qualifier, tokens.identifier(template_name.token()));
        named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (x.ambiguous)
            return not_supported_because(
                n, "temp.class.spec",
                "an ambiguous name of a variable partial specialization");
    } else {
        template_id_name(id, x, named);
    }
    TemplateRef vt = variable_template_of(named);
    if (!vt)
        return not_supported_because(
            n, "temp.class.spec",
            "a partial specialization naming no variable template");
    const FunctionTemplate primary = function_templates[vt];
    /* [temp.class.spec]/6: a member variable template's in another class,
       where the primary may not be defined (clang: "variable template
       partial specialization of 'N' not in class 'A' ...") */
    if (!qualifier && entity_table[outer].kind == Entity::Kind::ClassType &&
        is_class_entity(entity_table[primary.entity].enclosing) &&
        entity_table[primary.entity].enclosing != outer)
        return ill_formed(n,
                          "a member variable template's partial "
                          "specialization declared in another class",
                          "temp.class.spec");
    /* [namespace.def]/8: an unqualified template-id looks in the inline
       namespaces of its scope */
    EntityIndex primary_home = entity_table[primary.entity].enclosing;
    while (primary_home != outer && primary_home &&
           entity_table[primary_home].inline_)
        primary_home = entity_table[primary_home].enclosing;
    if (parameters.empty() || function_templates[vt].name != named ||
        primary_home != outer)
        return not_supported_because(n, "temp.class.spec",
                                     "a variable partial specialization with "
                                     "no parameters or elsewhere");
    uint32_t index = 0, first = 0;
    EntityIndex scope = 0;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, 0, index, scope,
                                         first));
    OwnedArray<TemplateArgument> arguments;
    partial_arguments++;
    declaring_specializations++;
    r = template_id_arguments_in(id, vt, scope, arguments);
    partial_arguments--;
    declaring_specializations--;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [temp.class.spec]/9.2: a parameter used only in an expression of
       an argument (<I + 5, I * 2>) is not deducible: not judged */
    for (const TemplateArgument &a : arguments) {
        if (a.template_entity &&
            entity_table[a.template_entity].details().expression)
            return not_supported_because(
                n, "temp.class.spec",
                "a partial specialization argument that is an expression");
        if (a.kind != TemplateArgument::KindT::Pack || a.count == UINT32_MAX)
            continue;
        for (uint32_t k = 0; k < a.count; k++) {
            EntityIndex d = pack_arguments[a.value + k].template_entity;
            if (d && entity_table[d].details().expression)
                return not_supported_because(
                    n, "temp.class.spec",
                    "a partial specialization pack argument containing an "
                    "expression");
        }
    }
    bool dependent = dependent_arguments(arguments);
    bool identity = primary_arguments(n, primary.declaration, arguments, first,
                                      parameters.size());
    /* [temp.class.spec]/9: more specialized than the primary */
    if (!dependent || identity)
        return not_supported_because(
            n, "temp.class.spec",
            "a variable partial specialization not more specialized");
    if (permuted_arguments(n, arguments, first, parameters.size()))
        return ill_formed(n,
                          "variable template partial specialization is not "
                          "more specialized than the primary template",
                          "temp.class.spec");
    /* [temp.class.spec]/1: prior instantiations for other arguments are
       unaffected. If this partial specialization would be selected for a
       prior use, no diagnostic is required. Keep the result cached at that
       use and consider this declaration on subsequent instantiations. */
    FunctionTemplate record;
    record.entity = primary.entity;
    record.declaration = n;
    record.declarator = declaration;
    record.first_parameter = first;
    record.parameter_count = parameters.size();
    record.is_variable = true;
    record.primary = vt;
    /* [temp.class.spec]/1: an early instantiation did not see it */
    if (primary.entity.index() < prefix_entities)
        later_partial_specialization = true;
    record.first_pattern = template_arguments.size();
    record.pattern_count = arguments.size();
    for (const TemplateArgument &a : arguments)
        template_arguments.append(a);
    function_templates.append(record);
    /* [basic.def.odr]/1: an equivalent partial specialization defined
       before (its initializer given in the class, then again outside it)
       is a redefinition; one declared there without an initializer is
       defined here */
    bool primary_unusable = function_templates[vt].unusable;
    uint32_t prior = 0;
    if (!parameters.empty())
        prior = equivalent_partial_specializations(function_templates.size());
    if (prior) {
        FunctionTemplate &earlier =
            function_templates[TemplateRef::from_number(prior)];
        /* an out-of-class declaration is a definition, with an
           initializer or without; a class's gives a value only with one
           ([class.static.data]/4) */
        bool in_class = declaration.is(SyntaxKind::MemberDeclaration);
        bool was_declared = declared_extern(earlier.declarator) &&
                            !declares_initializer(earlier.declarator);
        bool declares =
            declared_extern(declaration) && !declares_initializer(declaration);
        bool defined_outside =
            earlier.definition ||
            (!earlier.declarator.is(SyntaxKind::MemberDeclaration) &&
             !was_declared);
        if ((!in_class && !declares && defined_outside) ||
            (declares_initializer(declaration) &&
             declares_initializer(earlier.declarator)))
            return ill_formed(n,
                              "redefinition of a variable partial "
                              "specialization",
                              "basic.def.odr");
        /* (the types compared as written) */
        if (!in_class && earlier.declarator.is(SyntaxKind::SimpleDeclaration) &&
            declaration.is(SyntaxKind::SimpleDeclaration) &&
            (!same_specifiers_but_extern(
                 first_element(earlier.declarator.elements()),
                 first_element(declaration.elements())) ||
             /* ... and the ptr-operators before the template's name (the
                parameters' names may differ) */
             !same_ptr_operators(first_element(earlier.declarator.elements(1)),
                                 first_element(declaration.elements(1)))))
            return not_supported_because(
                n, "temp.spec.partial",
                "a variable partial specialization declared again with "
                "another type");
        /* the definition of one declared only: that partial
           specialization, not a second one, and no redefinition that
           makes the template unusable */
        function_templates[vt].unusable = primary_unusable;
        if (!in_class) {
            /* (without an initializer the class's declaration stays the
               one instantiated) */
            if (declares_initializer(declaration) ||
                (was_declared && !declares))
                earlier = function_templates[TemplateRef::from_number(
                    function_templates.size())];
            if (!declares)
                earlier.definition = declaration;
            forget_template(function_templates.size() - 1);
        }
    }
    return AnalysisResult::WellFormed;
}

/*
 * [temp.class.spec]/1 (CWG 1980): a partial specialization
 * equivalent to another of the template (each at least as specialized as
 * the other: their arguments the same but for the names of their
 * parameters, void_t<typename T::a> and void_t<typename T::b> both void)
 * redeclares it, which [impl.clang] clang reports as a redefinition and then
 * uses neither; the template is not used ([temp.over.link]/7: functionally
 * equivalent but not equivalent, no diagnostic required).  The number of the
 * equivalent one, 0 for none.
 */
uint32_t SemanticAnalysis::equivalent_partial_specializations(uint32_t added)
{
    uint32_t equivalent = 0;
    const FunctionTemplate a =
        function_templates[TemplateRef::from_number(added)];
    for (uint32_t k = 0; k < function_templates.size(); k++) {
        const FunctionTemplate &o = function_templates.at_index(k);
        if (k + 1 == added || o.primary != a.primary || !o.parameter_count)
            continue;
        /* [temp.over.link]/7: the template-heads' constraints equivalent
           too */
        if (!same_constraints(a.declaration, o.declaration))
            continue;
        bool unknown = false;
        OrderingDeduction one, other;
        bool forward =
            class_at_least_as_specialized(added, k + 1, unknown, one);
        bool backward =
            class_at_least_as_specialized(k + 1, added, unknown, other);
        /* [ext:clang_trailing_pack_ordering] an ignored expansion on one
           side only orders the two */
        if (forward && backward && !unknown &&
            one.ignored_expansion == other.ignored_expansion) {
            function_templates[a.primary].unusable = true;
            equivalent = k + 1;
        }
    }
    return equivalent;
}

/*
 * [temp.class.spec]/9, [temp.class.order]: whether a partial
 * specialization's arguments are its own parameters, each once, in another
 * order than the primary's (template<class T, class U> struct S<U, T>):
 * deduction succeeds both ways, so it is not more specialized than the
 * primary template (a constrained one may be, [temp.constr.order]).
 */
bool SemanticAnalysis::permuted_arguments(
    SyntaxRef n, const OwnedArray<TemplateArgument> &arguments, uint32_t first,
    size_t count)
{
    if (arguments.size() != count || count > 32 || template_head_constrained(n))
        return false;
    uint32_t seen = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (arguments[i].kind == TemplateArgument::KindT::Pack)
            return false;
        bool found = false;
        for (uint32_t j = 0; j < count && !found; j++)
            if (argument_is_parameter(arguments[i],
                                      template_parameter_entities[first + j])) {
                if (seen & (1u << j))
                    return false;
                seen |= 1u << j;
                found = true;
            }
        if (!found)
            return false;
    }
    return true;
}

/*
 * [temp.class.spec]/9: "The specialization shall be more specialized than
 * the primary template": whether partial specialization n's arguments are
 * its parameters (first, count of them) in order, the primary's own,
 * unless n is constrained and the primary is not (/9 Example 1's #2:
 * more constrained, [temp.constr.order]); other cases are
 * [temp.class.order]'s, not analysed.
 */
bool SemanticAnalysis::primary_arguments(
    SyntaxRef n, SyntaxRef primary,
    const OwnedArray<TemplateArgument> &arguments, uint32_t first, size_t count)
{
    if (arguments.size() != count)
        return false;
    for (auto [i, parameter] :
         enumerate(template_parameter_entities.run(first, count)))
        if (!argument_is_parameter(arguments[i], parameter))
            return false;
    if (!template_head_constrained(n))
        return true;
    if (!template_head_constrained(primary))
        return false;
    /* [temp.class.spec]/9: a partial specialization with the same
       type-constraints as the primary template plus a requires-clause is
       strictly more constrained than the primary */
    if (head_constraint(n) && !head_constraint(primary)) {
        OwnedArray<SyntaxRef> spec_params, prim_params;
        SyntaxElement spec_head = first_element(n.elements());
        SyntaxElement prim_head = first_element(primary.elements());
        if (n.size() && spec_head.is(SyntaxKind::TemplateHead) &&
            primary.size() && prim_head.is(SyntaxKind::TemplateHead) &&
            template_head_list(spec_head, spec_params) &&
            template_head_list(prim_head, prim_params) &&
            spec_params.size() == prim_params.size()) {
            bool all_match = true;
            for (size_t i = 0; i < prim_params.size(); i++) {
                TemplateParameterParts sp, pp;
                if (!template_parameter_form(spec_params[i], sp) ||
                    !template_parameter_form(prim_params[i], pp)) {
                    all_match = false;
                    break;
                }
                if (pp.constraint &&
                    (!sp.constraint ||
                     !same_tokens(sp.constraint, pp.constraint))) {
                    all_match = false;
                    break;
                }
            }
            if (all_match)
                return false;
        }
    }
    return true;
}

/* whether the class is an explicit specialization of a class template (its
   definition is the template<> one), not an implicit instantiation */
bool SemanticAnalysis::explicitly_specialized_class(EntityIndex c) const
{
    uint32_t record = entity_table[c].instantiation.number();
    if (!record)
        return false;
    const InstantiationRecord &r =
        instantiations[InstantiationRef::from_number(record)];
    return r.specialization == c && r.pattern &&
           !function_templates[TemplateRef::from_number(r.pattern)]
                .parameter_count;
}

/*
 * [temp.expl.spec]/17: "A member class of a class template may be
 * explicitly specialized for a given implicit instantiation of the class
 * template", template<> struct S<int>::M; or with a class body.  The
 * implicit instantiation of the enclosing specialization has declared the
 * member (its class-specifier analysed again, [temp.inst]/1); the
 * specialization is the member's definition for that specialization only,
 * found as an out-of-class definition of a member class is.  A member the
 * template defines in its class is defined already there: not yet.
 */
bool SemanticAnalysis::member_class_specialization(SyntaxRef n,
                                                   SyntaxRef specifier,
                                                   AnalysisResult &result)
{
    SyntaxRef nested;
    TokenIndex id = 0;
    bool defines = specifier.is(SyntaxKind::ClassSpecifier);
    if (defines) {
        auto head = class_head_name(first_element(specifier.elements()));
        DeclarationTail parts(SyntaxRef(head), 0);
        if (head.is_node() && head.qualified_class_head_name() &&
            head.size() == 2 &&
            parts.first.is(SyntaxKind::NestedNameSpecifier) &&
            parts.second.is_token() && parts.second.is_identifier()) {
            nested = parts.first;
            id = parts.second.token();
        }
    } else if (specifier.size() == 3) {
        DeclarationTail parts(specifier, 1);
        if (parts.first.is(SyntaxKind::NestedNameSpecifier) &&
            parts.second.is_token() && parts.second.is_identifier()) {
            nested = parts.first;
            id = parts.second.token();
        }
    }
    if (!nested)
        return false;
    NominatedScope ns;
    AnalysisResult nr = nested_name_specifier(nested).into(ns);
    if (nr != AnalysisResult::WellFormed) {
        result = nr;
        return true;
    }
    if (!is_class_entity(ns.entity))
        return false;
    uint32_t record = entity_table[ns.entity].instantiation.number();
    if (!record ||
        instantiations[InstantiationRef::from_number(record)].specialization !=
            ns.entity)
        return false;
    /* [temp.expl.spec]/5: the members of an explicitly specialized class
       are defined as a normal class's, without template<> */
    if (explicitly_specialized_class(ns.entity)) {
        result = ill_formed(n,
                            "extraneous 'template<>' in the declaration of "
                            "a member of an explicitly specialized class",
                            "temp.expl.spec");
        return true;
    }
    EntityIndex member = entity_table.find(ns.entity, tokens.identifier(id));
    /* [temp.expl.spec]/7: a member class the enclosing specialization's
       instantiation has defined already (a use needed it complete) is
       specialized after that implicit instantiation */
    if (member && entity_table[member].kind == Entity::Kind::ClassType &&
        entity_table[member].defined && !entity_table[member].instantiation &&
        entity_table[member].details().explicitly_instantiated !=
            EntityDetails::InstantiationKind::Specialization) {
        result = ill_formed(n,
                            "a specialization shall be declared before the "
                            "first use that would cause an implicit "
                            "instantiation",
                            "temp.expl.spec");
        return true;
    }
    if (!member || entity_table[member].kind != Entity::Kind::ClassType ||
        entity_table[member].defined || entity_table[member].instantiation)
        return false;
    /* [temp.explicit]/10: not a member an explicit instantiation of the
       enclosing specialization instantiates */
    entity_table.set(entity_table[member],
                     &EntityDetails::explicitly_instantiated,
                     EntityDetails::InstantiationKind::Specialization);
    /* [temp.expl.spec]/17: the specialization is the member's definition
       for this specialization, not the template's, which the implicit
       instantiation had left to define where the class must be complete
       (define_deferred_member_class); one only declared leaves the member
       incomplete until it is defined */
    for (size_t i = 0; i < deferred_member_classes.size(); i++) {
        if (deferred_member_classes[i].member != member)
            continue;
        deferred_member_classes[i] =
            deferred_member_classes[deferred_member_classes.size() - 1];
        deferred_member_classes.resize(deferred_member_classes.size() - 1);
        break;
    }
    if (!defines) {
        result = AnalysisResult::WellFormed;
        return true;
    }
    FlagSet exempt(explicit_declaration_names, true);
    result = simple_declaration(first_element(n.elements(3)));
    return true;
}

/*
 * [temp.expl.spec]/1.7: "A member ... enumeration of a class template"
 * explicitly specialized for an implicit instantiation of the class
 * template, template<> enum A<int>::E : int {...};.  The instantiation
 * declared the member (opaque, its definition not yet instantiated); the
 * specialization defines it for that specialization only, as an
 * out-of-class definition of a member enumeration does.  /7: it shall be
 * declared before the use that would instantiate the member's definition:
 * one defined already is not specialized.
 */
bool SemanticAnalysis::member_enumeration_specialization(SyntaxRef n,
                                                         SyntaxRef specifier,
                                                         AnalysisResult &result)
{
    /* template<> enum class A<int>::E; (an opaque-enum-declaration, its
       parts its own) declares the specialization, its definition to follow
       ([dcl.enum]/3) */
    bool opaque = specifier.is(SyntaxKind::OpaqueEnumDeclaration);
    SyntaxElement head = specifier;
    if (!opaque)
        head = first_element(specifier.elements());
    if (!opaque && !head.is(SyntaxKind::EnumHead))
        return false;
    SyntaxRef nested;
    TokenIndex id = {};
    for (SyntaxElement part : head.elements())
        if (part.is(SyntaxKind::EnumHeadName) && part.size() == 2 &&
            first_element(part.elements())
                .is(SyntaxKind::NestedNameSpecifier) &&
            last_element(part.elements()).is_identifier()) {
            nested = first_element(part.elements());
            id = last_element(part.elements()).token();
        }
    if (!nested)
        return false;
    NominatedScope ns;
    AnalysisResult nr = nested_name_specifier(nested).into(ns);
    if (nr != AnalysisResult::WellFormed) {
        result = nr;
        return true;
    }
    if (!is_class_entity(ns.entity))
        return false;
    uint32_t record = entity_table[ns.entity].instantiation.number();
    if (!record ||
        instantiations[InstantiationRef::from_number(record)].specialization !=
            ns.entity)
        return false;
    /* [temp.expl.spec]/5: the members of an explicitly specialized class
       are defined as a normal class's, without template<> */
    if (explicitly_specialized_class(ns.entity)) {
        result = ill_formed(n,
                            "extraneous 'template<>' in the declaration of "
                            "a member of an explicitly specialized class",
                            "temp.expl.spec");
        return true;
    }
    EntityIndex member = entity_table.find(ns.entity, tokens.identifier(id));
    if (!member || entity_table[member].kind != Entity::Kind::Enumeration)
        return false;
    if (entity_table[member].defined) {
        result = ill_formed_at_token(
            id,
            "an explicit specialization shall be declared before the first "
            "use of the specialization that would cause an implicit "
            "instantiation: the member enumeration is defined already",
            "temp.expl.spec");
        return true;
    }
    /* (the template's definition waiting for it, of a scoped one,
       replaced: define_waiting_members) */
    define_waiting_members(ns.entity, id, false);
    if (opaque) {
        /* [dcl.enum]/3: a redeclaration has the same enum-key and
           underlying type (a scoped one's is int unless given) */
        bool scoped = false;
        FundamentalType fixed = FundamentalType::None;
        for (SyntaxElement part : head.elements()) {
            if (part.is(SyntaxKind::EnumKey)) {
                scoped = true;
                if (fixed == FundamentalType::None)
                    fixed = FundamentalType::Int;
            }
            if (part.is(SyntaxKind::EnumBase) && part.size() == 2) {
                Specified base;
                AnalysisResult br = decl_specifier_seq(
                    last_element(part.elements()), base, true);
                if (br != AnalysisResult::WellFormed) {
                    result = br;
                    return true;
                }
                fixed = fundamental_of(base.type);
            }
        }
        const EnumProperties &was = as_enumeration(member)->properties();
        if (was.scoped != scoped || !was.fixed_underlying ||
            was.underlying != fixed) {
            result = ill_formed_at_token(id,
                                         "each redeclaration of an "
                                         "enumeration shall have the same "
                                         "enum-key and underlying type",
                                         "dcl.enum");
            return true;
        }
        explicitly_specialized_enumerations.append(member);
        result = AnalysisResult::WellFormed;
        return true;
    }
    FlagSet exempt(explicit_declaration_names, true);
    result = simple_declaration(first_element(n.elements(3)));
    if (result == AnalysisResult::WellFormed)
        explicitly_specialized_enumerations.append(member);
    return true;
}

/* takes the record at that index back: the last one, or one that the analysis
   made others after, which stays as no template's */
void SemanticAnalysis::forget_template(size_t at)
{
    if (at + 1 == function_templates.size())
        function_templates.truncate(at);
    else
        function_templates[TemplateRef::at(at)] = FunctionTemplate();
    templates_by_primary.clear();
}

/*
 * [temp.class.spec]/1: "A partial specialization of a class template
 * provides an alternative definition of the template that is used instead
 * of the primary definition when the arguments in a specialization match
 * those given in the partial specialization."  [temp.expl.spec]/1: template<>
 * with no parameters, the class of those arguments.  A namespace-scope
 * class's definition whose class-head names the primary template, found by
 * the template-id's name, with arguments in terms of the specialization's
 * parameters; instantiate_class chooses it (matching_specialization).
 */
AnalysisResult SemanticAnalysis::class_specialization_definition(
    SyntaxRef n, SyntaxRef specifier, const OwnedArray<SyntaxRef> &parameters)
{
    const char *rule = "temp.class.spec";
    if (parameters.empty())
        rule = "temp.expl.spec";
    /* [temp.class.spec]/9: no default template argument in a partial
       specialization's template-parameter-list */
    for (SyntaxRef parameter : parameters)
        if (template_parameter_has_default(parameter))
            return ill_formed(parameter,
                              "default template arguments may not be used in "
                              "partial specializations",
                              "temp.class.spec");
    /* [temp.class.spec]/10: "The usual access checking rules do not apply
       to non-dependent names used to specify template arguments of the
       simple-template-id of the partial specialization" (as an explicit
       specialization's, [temp.spec]/6; accessible()) */
    FlagSet exempt(explicit_declaration_names, true);
    EntityIndex outer = current_scope;
    /* [temp.class.spec]/5: a partial specialization of a member class
       template is declared in the member's class (member_template_declaration
       leaves defining_class clear); an explicit one too ([temp.expl.spec]/2,
       CWG727: explicit_specialization leaves it clear) */
    bool member = entity_table[outer].kind == Entity::Kind::ClassType;
    if ((!is_namespace(outer) && !member) || defining_class)
        return not_supported_because(
            n, rule, "a class specialization in this scope or inside a class");
    /* [temp.expl.spec]/17: a member class of a class template
       specialization, template<> struct S<int>::M ... */
    if (parameters.empty() && n.size() == 4 &&
        first_element(n.elements(3)).is(SyntaxKind::SimpleDeclaration)) {
        AnalysisResult mr = AnalysisResult::WellFormed;
        if (member_class_specialization(n, specifier, mr))
            return mr;
    }
    /* [temp.expl.spec]/1 also declares a specialization without defining
       it: class-key simple-template-id ; (an elaborated-type-specifier),
       whose definition may follow */
    bool defines = specifier.is(SyntaxKind::ClassSpecifier);
    /* the specialization's simple-template-id: a name that is a token
       (a plain identifier) is not one */
    auto written = first_element(specifier.elements(1));
    if (defines)
        written = class_head_name(first_element(specifier.elements()));
    bool qualified_head = false;
    /* class-key nested-name-specifier simple-template-id ; */
    SyntaxRef nested_part;
    DeclarationTail named_parts(specifier, 1);
    if (!defines && specifier.size() == 3 &&
        named_parts.first.is(SyntaxKind::NestedNameSpecifier) &&
        named_parts.second.is(SyntaxKind::SimpleTemplateId)) {
        nested_part = named_parts.first;
        written = named_parts.second;
    } else if (!written.is_node()) {
        return not_supported_because(
            n, rule, "a class specialization head that is not a name");
    } else if (written.qualified_class_head_name() && written.size() == 2 &&
               first_element(written.elements())
                   .is(SyntaxKind::NestedNameSpecifier) &&
               last_element(written.elements())
                   .is(SyntaxKind::SimpleTemplateId)) {
        nested_part = first_element(written.elements());
        written = last_element(written.elements());
    }
    /* [temp.expl.spec]/2, [temp.class.spec]/6: in a class, by its
       member template's own name, not a qualified one (clang: "non-friend
       class member cannot have a qualified name"; a member's out of
       its class is in the class's scope, member_partial_class) */
    if (nested_part && member && !member_partial_class)
        return ill_formed(nested_part,
                          "a specialization declared in a class by a "
                          "qualified name",
                          rule);
    if (nested_part) {
        NominatedScope ns;
        if (member_partial_class)
            ns.entity = member_partial_class;
        else {
            AnalysisResult nr = nested_name_specifier(nested_part).into(ns);
            if (nr != AnalysisResult::WellFormed)
                return nr;
        }
        if (!is_class_entity(ns.entity) && !is_namespace(ns.entity))
            return not_supported_because(
                n, rule, "a specialization qualified by no class or namespace");
        /* [temp.expl.spec]/2: in a namespace enclosing the primary's
           (a member's: its class's, [temp.class.spec]/6) */
        EntityIndex home = ns.entity;
        if (is_class_entity(home) && is_namespace(current_scope))
            home = enclosing_namespace(home);
        if (is_namespace(home) && is_namespace(current_scope) &&
            !namespace_encloses(current_scope, home) &&
            !tokens.files.behavior.microsoft_extensions)
            return ill_formed(n,
                              "a specialization shall be declared in a "
                              "namespace enclosing the specialized template's",
                              "temp.expl.spec");
        outer = ns.entity;
        qualified_head = true;
    }
    LookupResult x;
    EntityIndex named = 0;
    if (qualified_head) {
        if (!written.size() || !first_element(written.elements()).is_token())
            return not_supported_because(n, rule,
                                         "a qualified specialization name that "
                                         "is not a plain template-id");
        x = lookup_qualified(
            outer, tokens.identifier(first_element(written.elements()).token()),
            LookupFilter::Any);
        if (x.unknown)
            named = x.unknown_entity;
        else
            named = x.entity;
    } else if (!template_id_name(written, x, named)) {
        return not_supported_because(
            n, rule,
            "a class specialization whose template-id is not resolved");
    }
    TemplateRef ct = class_template_of(named);
    /* [temp.class.spec]/6, [temp.expl.spec]/3: declared where the
       primary template is, by its name (not an injected-class-name) */
    /* [temp.class.spec]/1: what is specialized is a class template; a
       template template-parameter of the head (not in scope for the
       lookup above) is none */
    bool parameter_named = false;
    SyntaxElement specialized = written.simple_template_id().template_name();
    for (SyntaxRef parameter : parameters) {
        TemplateParameterParts form;
        if (!ct && !qualified_head && specialized &&
            template_parameter_form(parameter, form) &&
            form.template_template && form.id &&
            tokens.identifier(form.id) ==
                tokens.identifier(specialized.token()))
            parameter_named = true;
    }
    /* ... nor an enclosing template's template template-parameter */
    if (!ct && !qualified_head && named &&
        is_template_template_parameter(named))
        parameter_named = true;
    /* [temp.alias]/1, [temp.expl.spec]/1: an alias template has no
       specializations of its own (also the one an instantiation bound to
       such a parameter) */
    if (!ct && !qualified_head && named && alias_template_of(named))
        return ill_formed(n, "an alias template cannot be specialized",
                          "temp.alias");
    if (!ct && parameter_named)
        return ill_formed(n,
                          "a template template-parameter is not a class "
                          "template and cannot be specialized",
                          "temp.class.spec");
    if (!ct) {
        AnalysisResult refused = not_supported(n, rule);
        SyntaxElement template_name =
            written.simple_template_id().template_name();
        if (qualified_head && written.size() &&
            first_element(written.elements()).is_token())
            template_name = first_element(written.elements());
        if (template_name)
            template_name_detail(template_name.token(), x, named);
        return refused;
    }
    if (function_templates[ct].name != named)
        return not_supported_because(
            n, rule, "the name is a class template's injected-class-name");
    /* ... or in the namespace its inline namespaces are members of
       ([namespace.memdef]/3, [temp.expl.spec]/2), or in a namespace
       enclosing it ([temp.class.spec]/5: any scope in which the primary
       may be defined; found through a using-directive) */
    if (!declared_in_scope_of(function_templates[ct].entity, outer) &&
        !(is_namespace(outer) &&
          namespace_encloses(
              outer, entity_table[function_templates[ct].entity].enclosing))) {
        /* [temp.class.spec]/6, [temp.expl.spec]/2: a member class
           template's specialization in another class, where the primary
           may not be defined (clang: "... not in class 'A' or an
           enclosing namespace") */
        if (entity_table[outer].kind == Entity::Kind::ClassType &&
            is_class_entity(
                entity_table[function_templates[ct].entity].enclosing))
            return ill_formed(n,
                              "a member class template's specialization "
                              "declared in another class",
                              rule);
        return not_supported_because(
            n, rule,
            "a specialization of a class template declared in another scope");
    }
    const FunctionTemplate primary = function_templates[ct];
    uint32_t index = 0, first = 0;
    EntityIndex scope = 0;
    VTRY(r, template_parameter_scope(n, parameters, outer, 0, index, scope,
                                     first));
    /* the arguments, in the parameters' scope; what they record for
       claims is the template's */
    OwnedArray<TemplateArgument> arguments;
    partial_arguments++;
    declaring_specializations++;
    r = template_id_arguments_in(written, ct, scope, arguments);
    partial_arguments--;
    declaring_specializations--;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [temp.param]/14: a template parameter pack of a partial
       specialization followed by another parameter is ill-formed unless
       that one is deducible from the arguments (clang: "cannot be
       deduced"); a pack expansion that is not the last of a function
       type's parameters or of a specialization's arguments is a
       non-deduced context ([temp.deduct.type]/5.7): not judged */
    /* [temp.class.spec]/9.2: a parameter used only in expressions of the
       arguments (<I + 5, I * 2>), a non-deduced context, is not
       deducible: an error when no argument deduces anything */
    {
        bool expressions2 = false, deduces = false;
        for (const TemplateArgument &a : arguments) {
            if (a.template_entity &&
                entity_table[a.template_entity].details().expression)
                expressions2 = true;
            else if (a.template_entity || depends_on_template_parameter(a.type))
                deduces = true;
        }
        /* ([impl.clang] the partial specialization "will never be used":
           it is not recorded, and the template stays usable) */
        if (expressions2 && !deduces)
            return recovered_error_at(n.first_token(),
                                      "a partial specialization's template "
                                      "parameter is used only in non-deduced "
                                      "expressions of its arguments, and "
                                      "cannot be deduced",
                                      "temp.class.spec");
    }
    bool dependent = dependent_arguments(arguments);
    bool identity = primary_arguments(n, primary.declaration, arguments, first,
                                      parameters.size());
    /* [temp.class.spec]/9: arguments
       that are the primary's own parameters are more specialized when the
       constraints are more constrained than the primary's
       ([temp.constr.order]): template<input_iterator I> struct S<I> after
       template<input_or_output_iterator> struct S.  Both constrained:
       decided below, once the specialization is recorded. */
    /* [temp.class.order]/1: with the same arguments, a non-type parameter
       whose type is more specialized than the primary's (auto* p against
       auto v) makes the specialization more specialized */
    bool specialized_by_type = false;
    if (identity)
        for (size_t i = 0; i < parameters.size() && identity; i++) {
            const Entity &mine =
                entity_table[template_parameter_entities[first + i]];
            const Entity &theirs = entity_table
                [template_parameter_entities[primary.first_parameter + i]];
            /* (and an integral one of another integral type, int N
               against long: deducing the primary's from it fails,
               [temp.deduct.type]/17, the other way converts) */
            bool other_integral =
                is_integral(mine.type) && is_integral(theirs.type) &&
                !(mine.type.unqualified() == theirs.type.unqualified());
            if (mine.kind == Entity::Kind::None &&
                theirs.kind == Entity::Kind::None &&
                ((contains_placeholder(mine.type) &&
                  contains_placeholder(theirs.type) &&
                  !(mine.type == theirs.type)) ||
                 other_integral)) {
                identity = false;
                specialized_by_type = true;
            }
        }
    bool constrained_identity = identity && !parameters.empty() &&
                                template_head_constrained(n) &&
                                template_head_constrained(primary.declaration);
    /* a declaration without a definition is not recorded: not judged */
    if (constrained_identity && defines)
        identity = false;
    /* [temp.expl.spec]: no dependent argument; [temp.class.spec]/9: "The
       specialization shall be more specialized than the primary template"
       (primary_arguments) */
    /* [temp.class.spec]/9: parameters and no dependent argument is no
       specialization ([impl.clang] an error) */
    if (!parameters.empty() && !dependent && !identity)
        return ill_formed(n,
                          "a class template partial specialization does not "
                          "specialize any template argument",
                          "temp.class.spec");
    /* C++98 [temp.class.spec]/9: "The argument list of the
       specialization shall not be identical to the implicit argument list
       of the primary template" (unconstrained) */
    /* (each parameter the primary's own: as many, of the same kinds, a
       non-type one of the same type, a template template one with the
       same template-head) */
    bool same_parameters = false;
    {
        OwnedArray<SyntaxRef> spec_params, prim_params;
        SyntaxElement spec_head = first_element(n.elements());
        SyntaxElement prim_head = first_element(primary.declaration.elements());
        if (identity && n.size() && spec_head.is(SyntaxKind::TemplateHead) &&
            primary.declaration.size() &&
            prim_head.is(SyntaxKind::TemplateHead) &&
            template_head_list(spec_head, spec_params) &&
            template_head_list(prim_head, prim_params) &&
            spec_params.size() == prim_params.size() &&
            spec_params.size() == parameters.size())
            same_parameters = true;
        for (size_t i = 0; same_parameters && i < spec_params.size(); i++) {
            TemplateParameterParts sp, pp;
            if (!template_parameter_form(spec_params[i], sp) ||
                !template_parameter_form(prim_params[i], pp) ||
                sp.type != pp.type ||
                sp.template_template != pp.template_template ||
                sp.pack != pp.pack || sp.constraint || pp.constraint) {
                same_parameters = false;
                break;
            }
            if (sp.template_template &&
                (!sp.head || !pp.head || !same_tokens(sp.head, pp.head)))
                same_parameters = false;
            const Entity &mine =
                entity_table[template_parameter_entities[first + i]];
            const Entity &theirs = entity_table
                [template_parameter_entities[primary.first_parameter + i]];
            if (!sp.type && !sp.template_template &&
                (!(mine.type == theirs.type) ||
                 depends_on_template_parameter(mine.type)))
                same_parameters = false;
        }
    }
    if (identity && same_parameters && !parameters.empty() && dependent &&
        !template_head_constrained(n))
        return ill_formed(n,
                          "the argument list of a partial specialization "
                          "shall not be identical to the implicit argument "
                          "list of the primary template",
                          "temp.class.spec");
    if (parameters.empty() == dependent || identity)
        return not_supported_because(
            n, rule,
            "specialization arguments whose dependence does not fit its head");
    if (!parameters.empty() && !specialized_by_type &&
        permuted_arguments(n, arguments, first, parameters.size()))
        return ill_formed(n,
                          "class template partial specialization is not more "
                          "specialized than the primary template",
                          "temp.class.spec");
    /* [temp.expl.spec]/7, [temp.class.spec]/1: one declared after a
       specialization it would be used for was instantiated makes the
       program ill-formed (no diagnostic required); any instantiation
       before it is not analysed.  One of an explicit specialization is
       that specialization's own (declared, it is defined at its next
       use), never another's.  One named but not defined yet (a
       specialization's head, instantiate_class) is not instantiated */
    /* only an instantiation whose arguments this one matches would have
       used it: [temp.class.spec]/1, [temp.class.spec.match]/2 */
    const RecordChains &by_template = instantiations_of_templates();
    for (uint32_t i2 = by_template.first(primary.entity); i2;
         i2 = by_template.after(i2))
        if (const InstantiationRecord &r2 =
                instantiations[InstantiationRef::from_number(i2)];
            r2.template_entity == primary.entity && r2.specialization &&
            entity_table[r2.specialization].kind == Entity::Kind::ClassType &&
            (entity_table[r2.specialization].defined || r2.defining) &&
            !(r2.pattern &&
              !function_templates[TemplateRef::from_number(r2.pattern)]
                   .parameter_count) &&
            r2.argument_count == arguments.size()) {
            OwnedArray<TemplateArgument> d;
            OwnedArray<bool> set;
            for (size_t i = 0; i < parameters.size(); i++) {
                d.append(TemplateArgument());
                set.append(false);
            }
            bool match = true;
            matching_partial = true;
            for (size_t i = 0; i < arguments.size() && match; i++) {
                const TemplateArgument &y =
                    template_arguments[r2.first_argument + i];
                if (arguments[i].kind == TemplateArgument::KindT::Pack &&
                    y.kind == TemplateArgument::KindT::Pack)
                    match = deduce_pack_argument(arguments[i], y, d, set);
                else
                    match = deduce_argument(arguments[i], y, d, set);
            }
            matching_partial = false;
            if (match && !parameters.empty() && template_head_constrained(n)) {
                /* [temp.class.spec.match]/3: it is used for the instance
                   only if "the deduced template arguments satisfy the
                   associated constraints of the partial specialization":
                   judged on a provisional record of this one */
                bool all_set = true;
                for (bool i : set)
                    all_set = all_set && i;
                if (all_set) {
                    FunctionTemplate provisional;
                    provisional.entity = primary.entity;
                    provisional.declaration = n;
                    provisional.first_parameter = first;
                    provisional.parameter_count = parameters.size();
                    provisional.is_class = true;
                    provisional.primary = ct;
                    const size_t at = function_templates.size();
                    function_templates.append(provisional);
                    bool satisfied = true;
                    AnalysisResult judged = template_constraints_satisfied(
                        TemplateRef::at(at), d, satisfied);
                    forget_template(at);
                    if (judged != AnalysisResult::WellFormed)
                        return judged;
                    if (!satisfied)
                        match = false;
                }
            }
            /* [impl.clang] an explicit specialization (no
               template-parameters): clang's "explicit specialization of
               ... after instantiation" */
            if (match && parameters.empty())
                return ill_formed(n,
                                  "a specialization shall be declared "
                                  "before the first use that would cause "
                                  "an implicit instantiation",
                                  "temp.expl.spec");
            /* (a partial specialization declared after: no diagnostic is
               required, and the instantiation made stays) */
        }
    /* [temp.class.spec]/1: a partial specialization declared only is
       recorded by its definition */
    if (!defines && !parameters.empty())
        return AnalysisResult::WellFormed;
    FunctionTemplate record;
    record.entity = primary.entity;
    record.declaration = n;
    record.definition = 0;
    if (defines)
        record.definition = specifier;
    record.first_parameter = first;
    record.parameter_count = parameters.size();
    record.is_class = true;
    record.primary = ct;
    record.first_pattern = template_arguments.size();
    record.pattern_count = arguments.size();
    /* a second explicit specialization of the same arguments: a
       redefinition ([basic.def.odr]/1) */
    templates_by_primary.update(
        function_templates,
        [](const FunctionTemplate &t) { return t.primary; });
    for (uint32_t on = templates_by_primary.first(ct); on;
         on = templates_by_primary.after(on)) {
        FunctionTemplate &o = function_templates[TemplateRef::from_number(on)];
        if (o.primary != ct || o.parameter_count || !parameters.empty())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < o.pattern_count && same; i++)
            same = template_arguments[o.first_pattern + i] == arguments[i];
        if (!same)
            continue;
        /* [basic.def]/1: declared again, or defined after its
           declaration (the instantiations that named it define it at
           their next use, instantiate_class) */
        if (!defines)
            return AnalysisResult::WellFormed;
        if (o.definition)
            /* [basic.def.odr]/1: "No translation unit shall contain more
               than one definition of any ... class type ... or template" */
            return ill_formed(specifier,
                              "an explicit specialization shall not be "
                              "defined twice",
                              "basic.def.odr");
        o.declaration = n;
        o.definition = specifier;
        return AnalysisResult::WellFormed;
    }
    for (const TemplateArgument &a : arguments)
        template_arguments.append(a);
    function_templates.append(record);
    /* normalization substituting a composite argument (Foo<T&> into
       True<T*>) may fail, which makes it not more specialized
       ([temp.constr.normal]/1): not judged */
    composite_concept_arguments = 0;
    reference_arguments.clear();
    if (constrained_identity && defines &&
        (!more_constrained_specialization(function_templates.size(),
                                          ct.number()) ||
         composite_concept_arguments))
        return not_supported_because(
            n, rule,
            "a specialization whose arguments are the primary's and whose "
            "constraints are not more constrained");
    if (!parameters.empty())
        equivalent_partial_specializations(function_templates.size());
    if (function_templates.back().entity.index() < prefix_entities)
        later_partial_specialization = true;
    return AnalysisResult::WellFormed;
}

/*
 * [temp.class.spec.match]/1: "When a class template is used in a context
 * that requires an instantiation of the class, it is necessary to
 * determine whether the instantiation is to be generated using the primary
 * template or one of the partial specializations."  /2: "A partial
 * specialization matches a given actual template argument list if the
 * template arguments of the partial specialization can be deduced from the
 * actual template argument list" (exactly: [temp.deduct.type]/1's "make P
 * ... identical to A").  An explicit specialization of the arguments is
 * the specialization itself.  More than one partial specialization
 * matching is /1.2's partial ordering ([temp.class.order],
 * partial-ordering.cpp).
 */
/*
 * [temp.class.spec.match]/2-3 (C++20 [temp.spec.partial.match]): "If the
 * template arguments of a partial specialization cannot be deduced
 * because of the structure of its template-parameter-list and the
 * template-id, the program is ill-formed" ... "the deduced template
 * arguments are substituted into" the specialization's arguments: they
 * shall be valid and the same as the use's.  The specialization's
 * template-id analysed again with its parameters bound to what deduction
 * found; a failure there is no match ([temp.deduct]/8), the arguments
 * that aliases fold kept (void_t<typename T::type> of CWG 1558)
 */
AnalysisResult SemanticAnalysis::substitute_specialization(
    uint32_t specialization, const OwnedArray<TemplateArgument> &deduced,
    const TemplateArgument *arguments, uint32_t count, bool &substituted)
{
    substituted = false;
    const FunctionTemplate s =
        function_templates[TemplateRef::from_number(specialization)];
    SyntaxRef id = 0;
    if (s.is_variable) {
        /* [basic.lookup.unqual]/1: the template-id's name is looked up where
           the specialization was declared, a member variable template's in
           its class */
        ScopedValue<EntityIndex> declared_in(current_scope,
                                             entity_table[s.entity].enclosing);
        /* ... not from the member-specification of a class being defined
           now (a use while a class is instantiated): lookup_unqualified
           would start in that class and not reach the namespace the
           template is in, and no partial specialization would match */
        EntityIndex class_kept = defining_class;
        if (is_namespace(entity_table[s.entity].enclosing))
            class_kept = 0;
        ScopedValue<EntityIndex> not_in_class(defining_class, class_kept);
        id = variable_specialization_id(s.declarator);
        /* named by a qualified template-id, N::v<args> ([dcl.meaning]/1;
           it was checked where the specialization was declared) */
        if (!id && s.declarator.size() == 3) {
            SyntaxElement init = first_element(s.declarator.elements(1));
            SyntaxElement declared;
            if (init.is(SyntaxKind::InitDeclarator))
                declared = first_element(init.elements());
            if (declared)
                declared = declarator_id_under_pointers(SyntaxRef(declared));
            if (declared && declared.qualified_id() &&
                declared.qualified_id().size() == 2)
                id = last_element(declared.qualified_id().elements());
        }
    } else {
        SyntaxRef head = first_element(s.definition.elements());
        auto written = class_head_name(head);
        id = written;
        /* a member class template's partial specialization defined outside
           its class (template<class T> template<class U> struct
           S<T>::X<U*>): the arguments are the last template-id's, S<T> being
           bound where the specialization was declared */
        if (written.qualified_class_head_name() && written.size() == 2 &&
            first_element(written.elements())
                .is(SyntaxKind::NestedNameSpecifier) &&
            last_element(written.elements()).is(SyntaxKind::SimpleTemplateId))
            id = last_element(written.elements());
    }
    EntityIndex scope = entity_table.make(Entity::Kind::BlockScope, 0,
                                          entity_table[s.entity].enclosing);
    for (uint32_t i = 0; i < s.parameter_count; i++)
        bind_template_argument(scope, template_parameters_of(s)[i], deduced[i]);
    SubstitutionMark mark = mark_substitution();
    OwnedArray<TemplateArgument> again;
    substituting++;
    partial_arguments++;
    declaring_specializations++;
    AnalysisResult r =
        with_value(lookup_horizon, horizon_of(s.declaration), [&] {
            return template_id_arguments_in(id, s.primary, scope, again);
        });
    partial_arguments--;
    declaring_specializations--;
    substituting--;
    if (r == AnalysisResult::IllFormed && undo_substitution(mark))
        return AnalysisResult::WellFormed;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (again.size() != count)
        return AnalysisResult::WellFormed;
    for (uint32_t i = 0; i < count; i++)
        if (!(again[i] == arguments[i]))
            return AnalysisResult::WellFormed;
    substituted = true;
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::pack_pattern_parameters(QualifiedType t,
                                               OwnedArray<EntityIndex> &out,
                                               uint32_t depth) const
{
    if (depth > 8)
        return false;
    const struct Type &r = type_table[t.unqualified()];
    switch (r.kind) {
    case Type::Kind::TemplateParameter:
        if (!template_parameter_pack(r.entity))
            return false;
        if (std::find(out.begin(), out.end(), r.entity) == out.end())
            out.append(r.entity);
        return true;
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::Pointer:
        return pack_pattern_parameters(r.operand, out, depth + 1);
    case Type::Kind::Array:
        if (r.entity) {
            if (!template_parameter_pack(r.entity))
                return false;
            if (std::find(out.begin(), out.end(), r.entity) == out.end())
                out.append(r.entity);
        }
        return pack_pattern_parameters(r.operand, out, depth + 1);
    default:
        return false;
    }
}

bool SemanticAnalysis::pack_expansion_not_last(QualifiedType t,
                                               uint32_t depth) const
{
    if (depth > 8)
        return false;
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind == Type::Kind::Function) {
        CheckedSpan<const QualifiedType> list =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++) {
            if (type_table[list[i].unqualified()].kind ==
                    Type::Kind::PackExpansion &&
                i + 1 != r.parameter_count)
                return true;
            if (pack_expansion_not_last(list[i], depth + 1))
                return true;
        }
        return pack_expansion_not_last(r.operand, depth + 1);
    }
    if (r.kind == Type::Kind::PackExpansion)
        return pack_expansion_not_last(r.operand, depth + 1);
    if (r.kind == Type::Kind::Dependent &&
        entity_table[r.entity].instantiation) {
        uint32_t count = specialization_argument_count(r.entity);
        for (uint32_t i = 0; i < count; i++) {
            const TemplateArgument &a =
                specialization_template_argument(r.entity, i);
            if (a.kind == TemplateArgument::KindT::Type &&
                pack_expansion_not_last(a.type, depth + 1))
                return true;
            if (a.kind != TemplateArgument::KindT::Pack)
                continue;
            for (auto [k, argument] :
                 enumerate(pack_arguments.run(a.value, a.count))) {
                const TemplateArgument &e = argument;
                if (e.kind == TemplateArgument::KindT::Pack &&
                    e.count == UINT32_MAX && k + 1 != a.count)
                    return true;
            }
        }
    }
    return false;
}

/* [temp.deduct.type]/8: a partial specialization's argument x against
   the argument y it is matched with, the parameters it names deduced
   into d (set) */
bool SemanticAnalysis::deduce_argument(const TemplateArgument &x,
                                       const TemplateArgument &y,
                                       OwnedArray<TemplateArgument> &d,
                                       OwnedArray<bool> &set)
{
    if (x.kind != y.kind)
        return false;
    if (x.kind == TemplateArgument::KindT::Type)
        return deduce_type(x.type, y.type, d, set, true);
    if (!x.template_entity)
        return x == y;
    /* [temp.deduct.type]/5.5: a value-dependent argument other than a
       parameter's name (is_integral<T>::value) is a non-deduced context:
       the match is the one of the substituted arguments
       (substitute_specialization) */
    if (entity_table[x.template_entity].kind == Entity::Kind::DependentValue)
        return true;
    /* [temp.deduct.type]/13 (the type of a non-type parameter declared
       with a dependent type, R (*F)(A...)): the parameters of that type
       are deduced from the type of the argument; one with a placeholder
       (auto (*F)(int)) is compared with it so too */
    if (x.type.unqualified() &&
        (depends_on_template_parameter(x.type) ||
         (matching_partial && contains_placeholder(x.type))) &&
        y.type.unqualified() && !deduce_type(x.type, y.type, d, set, true))
        return false;
    if (!placeholder_type_deduces(x.type, y.type))
        return false;
    /* [temp.arg.nontype]/2: a reference parameter does not take a more
       qualified one's argument */
    if (x.type.unqualified() && y.type.unqualified()) {
        const struct Type &taking = type_table[x.type.unqualified()];
        const struct Type &given = type_table[y.type.unqualified()];
        if (taking.kind == Type::Kind::LvalueReference &&
            given.kind == Type::Kind::LvalueReference &&
            taking.operand.unqualified() == given.operand.unqualified() &&
            given.operand.cv().without(taking.operand.cv()))
            return false;
    }
    /* [impl.clang]: a parameter of another integral type than the
       primary's (template<unsigned char C> struct S<C>) takes the value
       converted as a converted constant expression would ([expr.const]/10):
       one it does not fit (S<256>) does not match */
    TemplateArgument value = y;
    if (x.kind == TemplateArgument::KindT::Value &&
        y.kind == TemplateArgument::KindT::Value && !y.template_entity &&
        is_integral(x.type) && is_integral(y.type) &&
        !(x.type.unqualified() == y.type.unqualified())) {
        if (!integral_value_converts(y.value, y.type, x.type, value.value))
            return false;
        value.type = QualifiedType::make(x.type.unqualified(), cv_none);
    }
    if (set[x.value])
        return d[x.value] == value;
    d[x.value] = value;
    set[x.value] = true;
    return true;
}

/* [temp.deduct.type]/13, [temp.class.order]/1: the placeholder types of
   two non-type parameters (auto* p, auto v) deduce from one another by their
   pointers: the type of x from the type of y when y has at least as many
   (auto from auto*, not auto* from auto), and a placeholder from a type
   that holds one, not the other way (auto * from auto (*)(T), not
   auto (*)(T) from auto *) */
bool SemanticAnalysis::placeholder_type_deduces(QualifiedType x,
                                                QualifiedType y) const
{
    if (!x.unqualified() || !y.unqualified() || !contains_placeholder(x) ||
        !contains_placeholder(y))
        return true;
    /* x's pointers are y's ... */
    while (type_table[x.unqualified()].kind == Type::Kind::Pointer) {
        if (type_table[y.unqualified()].kind != Type::Kind::Pointer)
            return false;
        x = type_table[x.unqualified()].operand;
        y = type_table[y.unqualified()].operand;
    }
    /* ... and below them x is the placeholder, which deduces from
       anything; or a type that holds one (auto (*)(T, U)'s function),
       which y's bare placeholder (auto *'s) is not */
    return type_table[x.unqualified()].kind == Type::Kind::Placeholder ||
           type_table[y.unqualified()].kind != Type::Kind::Placeholder;
}

/* an element of a pack of arguments that is itself a pack expansion */
bool SemanticAnalysis::is_expansion_element(const TemplateArgument &a)
{
    return a.kind == TemplateArgument::KindT::Pack && a.count == UINT32_MAX;
}

/* [temp.expl.spec]/1: an explicit specialization of exactly these arguments
   is the class; no partial specialization is matched (its arguments may need
   what these do not have: V8's MachineTypeOf<X> beside a partial
   specialization testing is_base_of<HeapObject, X>, X incomplete) */
uint32_t SemanticAnalysis::explicit_specialization(
    TemplateRef class_template, CheckedSpan<const TemplateArgument> arguments)
{
    auto by_primary = [](const FunctionTemplate &t) { return t.primary; };
    templates_by_primary.update(function_templates, by_primary);
    for (uint32_t n = templates_by_primary.first(class_template); n;
         n = templates_by_primary.after(n)) {
        const FunctionTemplate &s = function_templates.at_index(n - 1);
        if (s.parameter_count || s.pattern_count != arguments.size() ||
            s.unusable)
            continue;
        bool same = true;
        for (uint32_t i = 0; i < arguments.size() && same; i++)
            same = template_arguments[s.first_pattern + i] == arguments[i];
        if (same)
            return n;
    }
    return 0;
}

/* [temp.deduct.type]/9: the elements of a pack argument x (the
   partial specialization's, <I1, In...>) against the elements of y, each
   in turn; an element that is the expansion of the specialization's own
   pack (count UINT32_MAX, its last) takes the rest of y's as its pack */
bool SemanticAnalysis::deduce_pack_argument(const TemplateArgument &x,
                                            const TemplateArgument &y,
                                            OwnedArray<TemplateArgument> &d,
                                            OwnedArray<bool> &set)
{
    for (uint32_t k = 0; k < x.count; k++) {
        const TemplateArgument e = pack_arguments[x.value + k];
        if (is_expansion_element(e)) {
            /* /5.7: a pack expansion not at the end is a non-deduced
               context: not analysed; nor one of a pattern (no position) */
            if (ordering && k + 1 == x.count && e.value == UINT32_MAX) {
                /* partial ordering of two patterns that are not the packs'
                   names: not compared, each taken to match the other's
                   (function_template_order claims no such tie) */
                if (k + 1 != y.count)
                    return false;
                const TemplateArgument &last = pack_arguments[y.value + k];
                return is_expansion_element(last) && last.value == UINT32_MAX;
            }
            /* [temp.deduct.type]/5.7: the last expansion of a pattern that
               is no pack's name (Values+1 ...) is a non-deduced context:
               the substituted arguments decide ([temp.class.spec.match]/2) */
            if (!ordering && k + 1 == x.count && e.value == UINT32_MAX) {
                /* a pattern naming one pack through references, pointers
                   and cv (Tail&...): each remaining argument of y deduces
                   one element, as a function parameter pack's does */
                const QualifiedType pattern =
                    structured_pack_pattern(e.template_entity);
                OwnedArray<EntityIndex> names;
                bool usable = pattern.unqualified() &&
                              pack_pattern_parameters(pattern, names) &&
                              k <= y.count;
                for (EntityIndex name : names)
                    usable = usable && entity_table[name].value < d.size();
                if (usable) {
                    /* (the deduced element of each pack, argument by
                       argument: names.size() of them per argument) */
                    OwnedArray<TemplateArgument> collected;
                    for (uint32_t r = k; r < y.count; r++) {
                        const TemplateArgument &at =
                            pack_arguments[y.value + r];
                        if (at.kind != TemplateArgument::KindT::Type)
                            return false;
                        OwnedArray<TemplateArgument> one;
                        OwnedArray<bool> one_set;
                        for (size_t j = 0; j < d.size(); j++) {
                            one.append(d[j]);
                            one_set.append(set[j]);
                        }
                        for (EntityIndex name : names) {
                            one[entity_table[name].value] = TemplateArgument{};
                            one_set[entity_table[name].value] = false;
                        }
                        if (!deduce_type(pattern, at.type, one, one_set, true))
                            return false;
                        for (EntityIndex name : names) {
                            const uint64_t slot = entity_table[name].value;
                            if (!one_set[slot])
                                return false;
                            collected.append(one[slot]);
                        }
                    }
                    for (size_t i = 0; i < names.size(); i++) {
                        const uint64_t slot = entity_table[names[i]].value;
                        OwnedArray<TemplateArgument> rest;
                        for (size_t at = i; at < collected.size();
                             at += names.size())
                            rest.append(collected[at]);
                        const TemplateArgument deduced_pack =
                            make_pack({rest.data(), rest.size()});
                        /* (explicitly specified elements must be the same) */
                        if (set[slot]) {
                            if (!(d[slot] == deduced_pack))
                                return false;
                            continue;
                        }
                        d[slot] = deduced_pack;
                        set[slot] = true;
                    }
                    return true;
                }
                if (matching_partial) {
                    matched_nondeduced_pattern = true;
                    return true;
                }
            }
            /* /5.7: a pack expansion not at the end (tuple<Types..., int>)
               deduces nothing: the arguments before it did, the substituted
               arguments decide */
            if (!ordering && matching_partial && k + 1 != x.count &&
                k <= y.count) {
                matched_nondeduced_pattern = true;
                return true;
            }
            if (k + 1 != x.count || e.value == UINT32_MAX) {
                deduction_unknowns++;
                return false;
            }
            if (k > y.count)
                return false;
            OwnedArray<TemplateArgument> rest;
            for (uint32_t r = k; r < y.count; r++)
                rest.append(pack_arguments[y.value + r]);
            TemplateArgument p = make_pack({rest.data(), rest.size()});
            uint64_t at = e.value;
            if (set[at])
                return d[at] == p;
            d[at] = p;
            set[at] = true;
            return true;
        }
        if (k >= y.count ||
            !deduce_argument(e, pack_arguments[y.value + k], d, set))
            return false;
    }
    if (!ordering)
        return x.count == y.count;
    /* [temp.deduct.type]/9: "During partial ordering, if Ai was originally
       a pack expansion: if P does not contain a template argument
       corresponding to Ai then Ai is ignored" */
    for (uint32_t k = x.count; k < y.count; k++) {
        if (!is_expansion_element(pack_arguments[y.value + k]))
            return false;
        ordering->ignored_expansion = true;
    }
    return true;
}

AnalysisResult SemanticAnalysis::matching_specialization(
    SyntaxRef at, TemplateRef class_template, const TemplateArgument *arguments,
    uint32_t count, uint32_t &pattern, OwnedArray<TemplateArgument> &deduced)
{
    /* [temp.inst]/2: what the use needs complete is the specialization, not
       one that a partial specialization's arguments or constraints name */
    ScopedValue<uint32_t> complete(require_complete_class, 0);
    pattern = 0;
    deduced.clear();
    uint32_t matches = 0;
    /* the partial specializations that match, and their deduced
       arguments' place in all */
    OwnedArray<uint32_t> found, first_deduced;
    OwnedArray<TemplateArgument> all;
    uint32_t partial_count = 0;
    auto by_primary = [](const FunctionTemplate &t) { return t.primary; };
    templates_by_primary.update(function_templates, by_primary);
    for (uint32_t n = templates_by_primary.first(class_template); n;
         n = templates_by_primary.after(n))
        partial_count++;
    pattern = explicit_specialization(class_template, {arguments, count});
    if (pattern)
        return AnalysisResult::WellFormed;
    /* (deduction can declare templates: taken in as the walk goes on) */
    for (uint32_t n = templates_by_primary.first(class_template); n;
         templates_by_primary.update(function_templates, by_primary),
                  n = templates_by_primary.after(n)) {
        uint32_t k = n - 1;
        const FunctionTemplate s = function_templates.at_index(k);
        /* (unusable: [temp.class.spec.mfunc]/2, ignored) */
        if (s.pattern_count != count || s.unusable)
            continue;
        OwnedArray<TemplateArgument> d;
        OwnedArray<bool> set;
        for (uint32_t i = 0; i < s.parameter_count; i++) {
            d.append(TemplateArgument());
            set.append(false);
        }
        uint32_t unknowns = deduction_unknowns;
        bool match = true;
        matched_nondeduced_pattern = false;
        matching_partial = true;
        matching_substituted = true;
        /* [temp.class.order]/1: ordering dependent members involving a
           template template parameter is not yet implemented.  When there
           is no competing partial specialization, substitution alone can
           decide the non-deduced context ([temp.class.spec.match]/2). */
        for (uint32_t i = 0; i < s.parameter_count; i++) {
            EntityIndex parameter = template_parameters_of(s)[i];
            if (!template_template_parameter(parameter))
                continue;
            bool direct = false;
            for (const TemplateArgument &a :
                 template_arguments.run(s.first_pattern, s.pattern_count)) {
                if (a.kind == TemplateArgument::KindT::TemplateName &&
                    a.template_entity == parameter)
                    direct = true;
            }
            if (partial_count > 1 || !direct)
                matching_substituted = false;
        }
        /* [temp.deduct.type]/8: a bool parameter that is alone the
           noexcept-specifier of a function type in the pattern takes the
           value the argument's function type has: the types match with
           their noexcept-specifiers left out */
        OwnedArray<bool> lone_noexcept;
        bool any_lone = false;
        for (uint32_t i = 0; i < s.parameter_count; i++) {
            EntityIndex parameter = template_parameters_of(s)[i];
            bool lone = false;
            if (!template_parameter_pack(parameter) &&
                entity_table[parameter].name)
                for (SyntaxRef x : dependent_exception_specifications)
                    if (x.first_token() >= s.declaration.first_token() &&
                        x.first_token() < s.declaration.end_token() &&
                        x.end_token() == x.first_token() + 4 &&
                        tokens[x.first_token() + 2].kind ==
                            TokenKind::Identifier &&
                        tokens.identifier(x.first_token() + 2) ==
                            entity_table[parameter].name)
                        lone = true;
            lone_noexcept.append(lone);
            any_lone = any_lone || lone;
        }
        {
            ScopedValue ignoring(ordering_dependent_noexcept,
                                 ordering_dependent_noexcept || any_lone);
            for (uint32_t i = 0; i < count && match; i++) {
                const TemplateArgument x =
                    template_arguments[s.first_pattern + i];
                const TemplateArgument &y = arguments[i];
                if (x.kind == TemplateArgument::KindT::Pack &&
                    y.kind == TemplateArgument::KindT::Pack)
                    match = deduce_pack_argument(x, y, d, set);
                else
                    match = deduce_argument(x, y, d, set);
            }
        }
        matching_partial = false;
        matching_substituted = false;
        if (deduction_unknowns != unknowns)
            return not_supported_because(
                at, "temp.deduct.type",
                "a partial specialization whose deduction is unknown");
        /* [temp.deduct.type]/8: noexcept(B) of a function type in the
           pattern, value-dependent: the type keeps no B to deduce, so a
           mismatch is not known to be one */
        if (!match &&
            value_dependent_noexcept_in(s.declaration, s.definition)) {
            /* (a mismatch that stays with the noexcept-specifiers left out is
               no mismatch of theirs: libstdc++'s _Weak_result_type_impl of
               a function pointer against the member function pointer
               patterns, noexcept(_NE) in each) */
            OwnedArray<TemplateArgument> alike_deduced;
            OwnedArray<bool> alike_set;
            for (uint32_t i = 0; i < s.parameter_count; i++) {
                alike_deduced.append(TemplateArgument());
                alike_set.append(false);
            }
            bool alike = true;
            {
                ScopedValue ignoring(ordering_dependent_noexcept, true);
                matching_partial = true;
                for (uint32_t i = 0; i < count && alike; i++) {
                    const TemplateArgument x =
                        template_arguments[s.first_pattern + i];
                    const TemplateArgument &y = arguments[i];
                    if (x.kind == TemplateArgument::KindT::Pack &&
                        y.kind == TemplateArgument::KindT::Pack)
                        alike = deduce_pack_argument(x, y, alike_deduced,
                                                     alike_set);
                    else
                        alike = deduce_argument(x, y, alike_deduced, alike_set);
                }
                matching_partial = false;
            }
            if (alike)
                return not_supported_because(
                    at, "temp.deduct.type",
                    "a mismatch involving a value-dependent noexcept "
                    "specification");
        }
        if (!match)
            continue;
        if (!s.parameter_count) {
            pattern = k + 1;
            deduced.clear();
            return AnalysisResult::WellFormed;
        }
        /* (that value: the argument's function type's) */
        for (uint32_t i = 0; i < s.parameter_count; i++) {
            EntityIndex parameter = template_parameters_of(s)[i];
            if (set[i] || !lone_noexcept[i])
                continue;
            bool throws_not = false;
            bool found_function = false;
            for (uint32_t position = 0; position < count && !found_function;
                 position++) {
                if (arguments[position].kind != TemplateArgument::KindT::Type)
                    continue;
                QualifiedType t = arguments[position].type;
                for (;;) {
                    const struct Type &walked = type_table[t.unqualified()];
                    if (walked.kind == Type::Kind::Function) {
                        throws_not = walked.non_throwing;
                        found_function = true;
                        break;
                    }
                    if (walked.kind != Type::Kind::Pointer &&
                        walked.kind != Type::Kind::LvalueReference &&
                        walked.kind != Type::Kind::RvalueReference &&
                        walked.kind != Type::Kind::PointerToMember)
                        break;
                    t = walked.operand;
                }
            }
            if (!found_function)
                continue;
            TemplateArgument value;
            value.kind = TemplateArgument::KindT::Value;
            value.type = entity_table[parameter].type;
            value.value = throws_not;
            d[i] = value;
            set[i] = true;
        }
        /* [temp.class.spec.match]/2: a parameter the arguments do not
           determine is not deduced (clang's "can never be used") */
        bool undeduced = false;
        /* (a pack the arguments leave out is deduced empty) */
        bool unset_pack = false;
        for (uint32_t i = 0; i < s.parameter_count; i++) {
            if (set[i])
                continue;
            if (template_parameter_pack(template_parameters_of(s)[i]))
                unset_pack = true;
            else
                undeduced = true;
        }
        if (undeduced)
            continue;
        /* a trailing pattern that is not the pack's name (Tail&...) is a
           non-deduced context here: the pack it names is not known empty */
        if (unset_pack && matched_nondeduced_pattern)
            return not_supported_because(
                at, "temp.class.spec",
                "a partial specialization with an undeduced parameter pack "
                "in a pattern");
        bool substituted = false;
        VTRY(again, substitute_specialization(k + 1, d, arguments, count,
                                              substituted));
        if (!substituted)
            continue;
        /* [temp.class.spec.match]/2: "and the deduced template arguments
           satisfy the associated constraints of the partial
           specialization, if any" */
        bool satisfied = true;
        /* [temp.spec.partial.member]: a member's definition outside a
           constrained partial specialization repeats its template-head;
           with dependent arguments there is nothing to check for
           satisfaction, only that the constraints are equivalent */
        if (declaring_member_head && dependent_arguments(d) &&
            head_constraint(s.declaration)) {
            satisfied = same_constraints(s.declaration, declaring_member_head);
        } else {
            VTRY(c, template_constraints_satisfied(TemplateRef::at(k), d,
                                                   satisfied));
        }
        if (!satisfied)
            continue;
        matches++;
        found.append(k + 1);
        first_deduced.append(all.size());
        for (const TemplateArgument &a : d)
            all.append(a);
    }
    if (!matches)
        return AnalysisResult::WellFormed;
    /* [temp.class.spec.match]/1.2: "If more than one matching
       specialization is found, the partial order rules ([temp.class.order])
       are used to determine whether one of the specializations is more
       specialized than the others.  If none of the specializations is more
       specialized than all of the other matching specializations, then the
       use of the class template is ambiguous and the program is
       ill-formed" (the ambiguity, or an order analysis cannot tell:
       unsupported) */
    size_t chosen = found.size();
    for (size_t i = 0; i < found.size() && chosen == found.size(); i++) {
        bool best = true;
        for (size_t j = 0; j < found.size() && best; j++) {
            if (i == j)
                continue;
            bool unknown = false;
            OrderingDeduction one, other;
            bool forward =
                class_at_least_as_specialized(found[i], found[j], unknown, one);
            bool backward = class_at_least_as_specialized(found[j], found[i],
                                                          unknown, other);
            if (unknown)
                return not_supported_because(
                    at, "temp.class.order",
                    "partial specializations whose ordering is unknown");
            best = forward;
            if (!forward || !backward)
                continue;
            /* [ext:clang_trailing_pack_ordering] the one whose pack the
               other had nothing for is the less specialized */
            if (one.ignored_expansion != other.ignored_expansion)
                best = other.ignored_expansion;
            else
                /* [temp.func.order]/6.2.2: equivalent arguments, the more
                   constrained is more specialized */
                best = more_constrained_specialization(found[i], found[j]);
        }
        if (best)
            chosen = i;
    }
    /* (known for specializations without constraints whose arguments
       are all non-type ones, CWG1315's B<I, I * 2, K> and B<I, I + 1, K>;
       ambiguity of others is not told from an order not analysed) */
    bool values_only = chosen == found.size();
    for (size_t i = 0; values_only && i < found.size(); i++) {
        const FunctionTemplate &f =
            function_templates[TemplateRef::from_number(found[i])];
        if (head_constraint(f.declaration))
            values_only = false;
        for (uint32_t k = 0; values_only && k < f.pattern_count; k++) {
            /* (or a type that is a template parameter alone, or names
               none: X<T, int> and X<int, T>) */
            const TemplateArgument &a = template_arguments[f.first_pattern + k];
            bool simple_type = a.kind == TemplateArgument::KindT::Type &&
                               (type_table[a.type.unqualified()].kind ==
                                    Type::Kind::TemplateParameter ||
                                !depends_on_template_parameter(a.type));
            if (a.kind != TemplateArgument::KindT::Value && !simple_type)
                values_only = false;
        }
    }
    if (values_only)
        return ill_formed(at,
                          "ambiguous partial specializations: none is more "
                          "specialized than the other matching ones",
                          "temp.class.spec.match");
    if (chosen == found.size())
        return not_supported_because(
            at, "temp.class.order",
            "no most specialized partial specialization");
    pattern = found[chosen];
    deduced.clear();
    for (uint32_t i = 0;
         i <
         function_templates[TemplateRef::from_number(pattern)].parameter_count;
         i++)
        deduced.append(all[first_deduced[chosen] + i]);
    return AnalysisResult::WellFormed;
}

/* a value-dependent noexcept-specifier (dependent_exception_specifications)
   inside the declaration n, in its template-arguments: one in the
   member-specification of its class-specifier definition (a member
   function's, as less<void>'s operator()) is no part of the pattern
   ([temp.class.spec.match]/2 matches the template argument list) */
bool SemanticAnalysis::value_dependent_noexcept_in(SyntaxRef n,
                                                   SyntaxRef definition) const
{
    if (!n)
        return false;
    TokenIndex first = n.first_token(), end = n.end_token();
    if (definition && definition.is(SyntaxKind::ClassSpecifier) &&
        definition.size() &&
        first_element(definition.elements()).end_token() < end)
        end = first_element(definition.elements()).end_token();
    for (SyntaxRef d : dependent_exception_specifications)
        if (d.first_token() >= first && d.first_token() < end)
            return true;
    return false;
}

} // namespace cplusplus
