/*
 * function-template.cpp: [temp.fct] Function templates: a function template's
 * declaration and definition, and a template-id naming one's specialization by
 * its value ([temp.names], [over.over]).
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/* [class.conv.fct]/6: whether the conversion-type-id of the
   conversion-function-id id has a placeholder type (auto, decltype(auto))
   among its type-specifiers */
static bool conversion_has_placeholder(SyntaxRef id)
{
    if (id.size() != 2 || first_element(id.elements(1)).is_token())
        return false;
    SyntaxRef seq = first_element(id.elements(1));
    if (seq.is(SyntaxKind::ConversionTypeId))
        seq = first_element(seq.elements());
    for (auto child : seq.elements())
        if (child.is(StandardKeyword::Auto) ||
            child.is(SyntaxKind::PlaceholderTypeSpecifier))
            return true;
    return false;
}

/*
 * A function template's decl-specifier-seq, after the lead GNU attributes
 * of definition (its specializations'), and declarator, in the
 * template-parameters' scope; what they record for claims is the
 * template's, which clang has no claim for.  member_of: a member function
 * template's class, whose cv-qualifier-seq is the member's ([dcl.fct]/6);
 * a constructor template's declarator ([temp.mem]/1) declares no type
 * ([class.ctor]/4), its decl-specifier-seq optional.
 */
AnalysisResult SemanticAnalysis::function_template_declarator(
    SyntaxRef definition, uint32_t lead, Optional<sema::Class> member_of,
    sema::Scope scope, Specified &s, DeclaratorMeaning &m, QualifiedType &type)
{
    bool specifiers = first_element(definition.elements(lead))
                          .is(SyntaxKind::DeclSpecifierSeq);
    bool constructor =
        member_of && declares_special_member(
                         member_of->to_class(),
                         first_element(definition.elements(lead + specifiers)));
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    ScopedValue in_scope(current_scope, scope);
    /* [class.access]/6: the types of a friend function template's
       declaration outside the class have the friend's access */
    ClassHeadContext head;
    if (!member_of && !defining_class && !function_state.active) {
        SyntaxElement id = DeclaratorParts::of_declaration(definition).id;
        if (id && id.is_identifier()) {
            head.scope = scope.innermost_namespace();
            head.name = tokens.identifier(id.token());
        }
    }
    ScopedValue<ClassHeadContext> function_context(friend_function_head, head);
    /* [dcl.spec.auto]/3: a declared return type with a placeholder,
       deduced per specialization (instantiate) */
    placeholder_allowed = true;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (constructor && specifiers)
        r = constructor_specifiers(first_element(definition.elements(lead)), s);
    else if (specifiers) {
        /* [class.conv.fct]/2: a conversion function may be explicit */
        SyntaxRef conversion;
        if (member_of)
            conversion = conversion_function_id_of(definition);
        ScopedValue allowed(explicit_allowed, explicit_allowed || conversion);
        r = decl_specifier_seq(first_element(definition.elements(lead)), s,
                               false);
    }
    uint32_t attributes = lead;
    for (SyntaxElement part : definition.elements()) {
        if (!attributes || r != AnalysisResult::WellFormed)
            break;
        attributes--;
        r = gnu_attribute_specifier(part, s);
    }
    if (r == AnalysisResult::WellFormed) {
        type = s.type;
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        function_parameters.clear();
        /* [class.conv.fct]/1: a conversion function template's type is
           its conversion-type-id's, in the template-parameters' scope */
        SyntaxRef conversion;
        if (member_of)
            conversion = conversion_function_id_of(definition);
        if (conversion && s.has_type)
            r = ill_formed(first_element(definition.elements(lead)),
                           "no return type can be specified for a "
                           "conversion function",
                           "class.conv.fct");
        else if (conversion && conversion_has_placeholder(conversion))
            r = ill_formed(conversion,
                           "a conversion function template shall not have a "
                           "deduced return type",
                           "class.conv.fct");
        else if (conversion)
            r = qualified_conversion_type(definition, conversion, type);
    }
    if (r == AnalysisResult::WellFormed) {
        /* [temp.decls]/1: "A template-id ... shall not be specified in the
           declaration of a primary template declaration" (a function
           template has no partial specialization) */
        SyntaxElement id =
            first_element(definition.elements(lead + specifiers));
        bool function_declarator = false;
        while (id.is_node()) {
            if (id.is(SyntaxKind::PtrDeclarator) && id.size()) {
                id = last_element(id.elements());
            } else if (id.is(SyntaxKind::Declarator,
                             SyntaxKind::NoptrDeclarator) &&
                       id.size()) {
                function_declarator =
                    id.size() >= 2 &&
                    first_element(id.elements(1)).parameters_and_qualifiers();
                id = first_element(id.elements());
            } else {
                break;
            }
        }
        /* (a static data member's variable template may be partially
           specialized, [temp.class.spec]) */
        if (function_declarator && id.is(SyntaxKind::SimpleTemplateId))
            r = ill_formed(id,
                           "a template-id shall not be the name of a primary "
                           "function template's declaration",
                           "temp.decls");
    }
    if (r == AnalysisResult::WellFormed) {
        if (member_of)
            member_template_declarator(1);
        if (constructor)
            r = constructor_template_declarator(
                definition,
                first_element(definition.elements(lead + specifiers)), type, m);
        else
            r = declarator(
                definition,
                first_element(definition.elements(lead + specifiers)), type, m);
        if (member_of)
            member_template_declarator(0);
        if (r == AnalysisResult::WellFormed)
            r = misplaced_function_qualifiers(definition, type,
                                              member_of.has_value());
    }
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    return r;
}

/*
 * [ext:gnu_attributes] a function template's attributes: its
 * specializations' symbols' (given them at instantiation) and the GNU
 * attributes of allowed, one abi_tag; any other is not analysed
 * (subclause).
 */
AnalysisResult SemanticAnalysis::function_template_attributes(
    SyntaxRef n, const Specified &s, const DeclaratorMeaning &m,
    GnuFlags allowed, const char *subclause, GnuAttributeSet &g)
{
    g = m;
    join_gnu_attributes(g, s);
    /* [temp.pre]/5 ([dcl.spec.auto]/3 for a placeholder parameter): a
       template declares no typedef-name ([impl.clang] "a typedef cannot be
       a template", "'auto' not allowed in function prototype that is not
       a function declaration") */
    if (s.typedef_)
        return ill_formed(n,
                          "a function template, or a typedef with a "
                          "placeholder parameter type, declares no "
                          "typedef-name",
                          "temp.pre");
    /* [dcl.stc]/1: extern, a storage-class-specifier, names the linkage a
       function template has anyway ([basic.link]/3) */
    if (s.typedef_ ||
        g.gnu_flags.without(gnu_function_symbol_flags | allowed |
                            GnuFlag::Dllimport) ||
        g.aligned || g.section || m.asm_label ||
        (s.abi_tag && m.abi_tag && s.abi_tag != m.abi_tag))
        return not_supported_because(
            n, subclause,
            "a function template with an unhandled specifier or attribute");
    return AnalysisResult::WellFormed;
}

/*
 * [temp.fct]/1: "A function template defines an unbounded set of related
 * functions."  One defined at namespace scope with type parameters only
 * (template<class T, typename U> R f(P...) { ... }): its declarator is
 * analysed with each parameter's name a typedef-name of its
 * template-parameter type, which gives the template's function type (what
 * deduction compares a call's arguments with, and what the specialization's
 * name encodes, [abi:mangle.function-type]); its body is analysed per
 * specialization (instantiate).  The template's name stays the one
 * hold_names binds, which a call finds (call, postfix-expression.cpp); any
 * other use of it is [temp.names].
 */
AnalysisResult
SemanticAnalysis::function_template_definition(SyntaxRef n,
                                               SyntaxRef definition)
{
    sema::Scope outer = current_scope;
    OwnedArray<SyntaxRef> parameters;
    /* [temp.param]/14: a function template's pack may be followed by
       parameters that are deduced or have defaults */
    /* [class.friend]/2, [class.access]/6: the template-head of a friend
       function template belongs to the befriended entity */
    ClassHeadContext befriended_head;
    if (is_namespace(declared_or_none(outer)) && !function_state.active) {
        SyntaxElement id = DeclaratorParts::of_declaration(definition).id;
        if (id && id.is_identifier()) {
            befriended_head.scope = outer;
            befriended_head.name = tokens.identifier(id.token());
            befriended_head.template_head = true;
        }
    }
    ScopedValue<ClassHeadContext> head_context(friend_function_head,
                                               befriended_head);
    VTRY(head, template_head_parameters(n, parameters, true, true, true, true));
    /* a function-definition, or a simple-declaration of one declarator
       without an initializer: the template declared, defined later;
       [ext:gnu_attributes] before it, its specializations' */
    bool defines = definition.is(SyntaxKind::FunctionDefinition);
    uint32_t lead = leading_gnu_attributes(definition);
    SyntaxTail tail(definition, lead);
    /* [dcl.decl]/4: a trailing requires-clause (trailing_constraint),
       where the template-head has none */
    uint32_t trailing = static_cast<bool>(trailing_constraint(n));
    if (trailing && head_constraint(n))
        return not_supported_because(
            n, "temp.constr",
            "a function template with requires-clauses both in head and after");
    /* (a plain identifier declares one through a typedef of function
       type, [dcl.fct]/13) */
    bool typedef_declared = !defines && tail[1].is_identifier();
    if (tail.size() != 3 + trailing ||
        !tail[0].is(SyntaxKind::DeclSpecifierSeq) ||
        (tail[1].is_token() && !typedef_declared) ||
        (defines && !tail[2 + trailing].is(SyntaxKind::FunctionBody,
                                           SyntaxKind::FunctionTryBlock)) ||
        (!defines &&
         (!tail[2 + trailing].is(PreprocessingOpOrPunc::Semicolon) ||
          (!tail[1].is(SyntaxKind::NoptrDeclarator, SyntaxKind::PtrDeclarator,
                       SyntaxKind::Declarator) &&
           !typedef_declared))))
        return not_supported_because(
            n, "temp.fct",
            "a function template declaration of an unhandled form");
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    sema::Scope lookup_outer = scope_at(outer);
    if (defining_class)
        lookup_outer = scope_of(defining_class);
    VTRY(declared,
         template_parameter_scope(n, parameters, scope_at(lookup_outer), 0,
                                  index, scope, first));
    Specified s;
    DeclaratorMeaning m;
    QualifiedType type;
    ScopedValue<bool> unchecked(enable_if_template_allowed, true);
    ScopedValue<uint32_t> unanalysed(enable_ifs_unanalysed, 0);
    /* [temp.decls]/1: a function template has no partial specialization
       (template<class T> void f<T*>()): [impl.clang] the declaration is
       dropped, f stays what it was */
    {
        DeclaratorParts parts = DeclaratorParts::of_declaration(definition);
        if (parts.id &&
            parts.id.is(SyntaxKind::SimpleTemplateId, SyntaxKind::TemplateId) &&
            parts.noptr && parts.noptr.size() >= 2 &&
            first_element(parts.noptr.elements(1))
                .parameters_and_qualifiers() &&
            !defining_class && !instantiation_depth)
            return recovered_error_at(parts.id.first_token(),
                                      "a template-id shall not be the name "
                                      "of a primary function template's "
                                      "declaration",
                                      "temp.decls");
    }
    VTRY(r,
         function_template_declarator(definition, lead, {}, scope, s, m, type));
    /* an operator function template (libc++'s byte& operator<<=(byte&,
       _Integer)) or a numeric literal operator template
       (template<char...> operator""_x(), [over.literal]/5) */
    if (!m.has_id || !m.qualifier.is_global() ||
        (m.allocation != AllocationFunction::None && !outer.is_global()) ||
        function_qualified() ||
        type_table[type.unqualified()].kind != Type::Kind::Function)
        return not_supported_because(
            n, "temp.fct",
            "a function template declarator of an unhandled form");
    if (m.allocation != AllocationFunction::None)
        VTRY_SET(r, allocation_template_form(n, m, type, "temp.fct"));
    if (m.literal_operator) {
        Optional<sema::Declared> tp;
        if (parameters.size() == 1)
            tp = template_parameter_entities[first];
        bool char_pack =
            tp && template_parameter_is_pack(first) &&
            entity_table[tp].kind == Entity::Kind::None &&
            fundamental_of(entity_table[tp].type) == FundamentalType::Char;
        bool class_nttp =
            tp && !template_parameter_is_pack(first) &&
            entity_table[tp].kind == Entity::Kind::None &&
            (type_table[entity_table[tp].type.unqualified()].kind ==
                 Type::Kind::ClassType ||
             type_table[entity_table[tp].type.unqualified()].kind ==
                 Type::Kind::Placeholder);
        /* [impl.clang] template<class C, C...>, a string literal's */
        bool string_pack = false;
        if (parameters.size() == 2 && template_parameter_entities[first] &&
            template_parameter_entities[first + 1] &&
            !template_parameter_is_pack(first) &&
            template_parameter_is_pack(first + 1)) {
            const Entity &type_parameter =
                entity_table[template_parameter_entities[first]];
            const Entity &pack =
                entity_table[template_parameter_entities[first + 1]];
            string_pack = type_parameter.kind == Entity::Kind::TypedefName &&
                          pack.kind == Entity::Kind::None &&
                          pack.type == type_parameter.type;
        }
        if ((!string_pack &&
             (parameters.size() != 1 || (!char_pack && !class_nttp))) ||
            type_table[type.unqualified()].parameter_count != 0)
            return ill_formed(n,
                              "a literal operator template whose parameter "
                              "list is not allowed",
                              "over.literal");
    }
    if (c_language)
        return ill_formed(n, "a function template with C language linkage",
                          "temp.fct");
    /* [temp.res]/6: the definition's constructs that depend on no
       template parameter, checked here */
    if (defines && !defining_class && is_namespace(declared_or_none(outer)))
        definition_checks(n, tail[1], tail[2 + trailing], scope, first,
                          parameters.size());
    GnuAttributeSet attributes;
    VTRY_SET(r,
             function_template_attributes(
                 n, s, m, gnu_inline_flags | GnuFlag::EnableIf | GnuFlag::Used,
                 "temp.fct", attributes));
    /* [dcl.fct.default]/4: the trailing parameters with a default
       argument */
    uint32_t defaults = 0;
    for (const ParameterMeaning &p : function_parameters) {
        /* [temp.arg.explicit]/4: a function parameter pack takes no
           argument; it does not end the defaults before it */
        if (type_table[p.type.unqualified()].kind == Type::Kind::PackExpansion)
            continue;
        if (!p.default_argument)
            defaults = 0;
        else
            defaults++;
    }
    /* [temp.variadic]/7: "A pack whose name appears within the pattern of
       a pack expansion is expanded by that pack expansion"; a pack named
       outside one is ill-formed (/7), which the template's own declarator
       does not tell apart from a pattern analysis has no rules for: the
       last parameter's type the only pack expansion, a function parameter
       pack of the template parameter pack (its only one) */
    {
        uint32_t last = parameters.size() - 1;
        uint32_t packs = 0;
        for (uint32_t i = 0; i < parameters.size(); i++)
            if (template_parameter_is_pack(first + i)) {
                last = i;
                packs++;
            }
        const struct Type ft = type_table[type.unqualified()];
        CheckedSpan<const QualifiedType> list =
            type_table.parameters(type.unqualified());
        /* [temp.param]/14: "A template parameter pack of a function
           template shall not be followed by another template parameter
           unless that template parameter can be deduced from the
           parameter-type-list": several packs, each named only in pack
           expansions inside the parameters' types (tuple<A...>,
           seq<N...>), no function parameter pack */
        if (packs > 1) {
            for (uint32_t i = 0; i < ft.parameter_count; i++) {
                const struct Type pt = type_table[list[i].unqualified()];
                if (pt.kind != Type::Kind::PackExpansion)
                    continue;
                /* a function parameter pack among them (index_sequence<I...>,
                   const Args &...): its pattern made of one of the packs */
                bool of_a_pack = false;
                for (uint32_t k = 0; k < parameters.size(); k++)
                    if (template_parameter_is_pack(first + k) &&
                        made_of_template_parameter(type_table, pt.operand,
                                                   entity_table, k))
                        of_a_pack = true;
                if (ft.variadic || !of_a_pack)
                    return not_supported_because(
                        n, "temp.variadic",
                        "a function parameter pack of an unhandled form");
            }
            for (uint32_t i = 0; i < parameters.size(); i++)
                if (template_parameter_is_pack(first + i) &&
                    !pack_only_expanded(
                        entity_table[template_parameter_entities[first + i]]
                            .name,
                        first_element(definition.elements(lead)).first_token(),
                        first_element(definition.elements(lead + 1))
                            .end_token()))
                    return not_supported_because(
                        n, "temp.variadic",
                        "several template parameter packs not only used in "
                        "pack expansions");
        }
        bool pack = packs == 1;
        uint32_t pack_name = 0;
        if (pack)
            pack_name =
                entity_table[template_parameter_entities[first + last]].name;
        /* the return type and the parameters' types: the pack named only
           in pack expansions (res<A...>, tuple<A...>&), each name of it
           followed by ... */
        if (pack &&
            made_of_template_parameter(type_table, ft.operand, entity_table,
                                       last) &&
            !pack_only_expanded(pack_name, tail[0].first_token(),
                                tail[0].end_token()))
            return not_supported_because(
                n, "temp.variadic",
                "a pack in the return type not only used in pack expansions");
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            const struct Type pt = type_table[list[i].unqualified()];
            if (pt.kind != Type::Kind::PackExpansion) {
                if (pack &&
                    made_of_template_parameter(type_table, list[i],
                                               entity_table, last) &&
                    !pack_only_expanded(pack_name, tail[1].first_token(),
                                        tail[1].end_token()))
                    return not_supported_because(
                        n, "temp.variadic",
                        "a pack in a parameter type not only used in pack "
                        "expansions");
                continue;
            }
            if (packs > 1)
                continue;
            if (!pack || ft.variadic ||
                !made_of_template_parameter(type_table, pt.operand,
                                            entity_table, last))
                return not_supported_because(
                    n, "temp.variadic",
                    "a function parameter pack of an unhandled form");
        }
    }
    uint32_t name = tokens.identifier(m.id);
    /* [namespace.memdef]/2, [dcl.meaning]/1: a namespace-qualified
       declarator-id defines a template of that namespace declared before,
       from an enclosing namespace */
    if (m.qualified_namespace) {
        if (!defines || !scope_at(outer).encloses(m.namespace_qualifier))
            return not_supported_because(
                n, "namespace.memdef",
                "a qualified function template declaration that is no "
                "definition in an enclosing namespace");
        outer = m.namespace_qualifier;
    }
    /* another declaration of a template declared before
       ([temp.over.link]/6: equivalent template-heads and function types),
       the first's record */
    Optional<sema::Declared> prior = scope_at(outer).bound(name);
    /* [basic.scope.declarative]/4: "Given a set of declarations in a single
       declarative region, each of which specifies the same unqualified name,
       they shall all refer to the same entity, or all refer to functions and
       function templates": a variable or an enumerator of the name is none
       of them */
    if (prior && (prior->as_enumerator() || as_variable(prior->index())))
        return ill_formed(n,
                          "a function template shall not be declared in a "
                          "scope that declares the name of a variable or "
                          "enumerator",
                          "basic.scope.declarative");
    OwnedArray<TemplateRef> group;
    if (prior)
        function_template_overloads(prior, group);
    TemplateRef earlier;
    for (TemplateRef g : group) {
        /* [temp.friend]/9: a friend template constrained by an enclosing
           template's parameter redeclares none: it is another template of
           the name, an overload ([temp.over]) */
        if (distinct_friend_template)
            break;
        /* [temp.over.link]/7: "Two function templates are equivalent if
           they are declared in the same scope, have the same name, have
           equivalent template-heads, and have return types, parameter
           lists, and trailing requires-clauses (if any) that are
           equivalent using the rules described above to compare
           expressions involving template parameters"; one that is not is
           another template of the name, an overload ([temp.over]) */
        const FunctionTemplate f = function_templates[g];
        /* [ext:gnu_attributes] [impl.clang] one with clang's enable_if is
           another template than one without */
        bool same = f.gnu_flags.has(GnuFlag::EnableIf) ==
                        attributes.gnu_flags.has(GnuFlag::EnableIf) &&
                    equivalent_template(f, n, first, parameters.size(), type);
        /* (two definitions with conditions written unalike are two) */
        if (same && attributes.gnu_flags.has(GnuFlag::EnableIf) &&
            f.definition && defines &&
            !template_parameters_renamed(f.declaration, n))
            same = false;
        /* [namespace.udecl]/13: one a using-declaration introduced joins
           the overload set with this one unless they are equivalent */
        /* [namespace.udecl]/14: in a namespace, a declaration of the
           same name and parameter-type-list as a function introduced by
           a using-declaration that does not declare the same one is
           ill-formed (clang's "declaration conflicts with target of using
           declaration" for a template too) */
        if (same && entity_table[f.entity].enclosing != outer &&
            is_namespace(declared_or_none(outer)) &&
            entity_table.bound_by_using(outer, name))
            return ill_formed(n,
                              "a function template declaration conflicts "
                              "with the target of a using-declaration in its "
                              "scope",
                              "namespace.udecl");
        if (same && entity_table[f.entity].enclosing != outer)
            return not_supported_because(n, "namespace.udecl",
                                         "a function template equivalent to "
                                         "one from a using-declaration");
        /* [temp.over.link]/5: two lambda-expressions are never
           equivalent */
        if (same && !(f.definition && defines && writes_lambda(n)))
            earlier = g;
    }
    if (m.qualified_namespace && !earlier)
        return not_supported_because(
            n, "dcl.meaning",
            "a qualified definition of no function template declared before");
    if (prior && earlier) {
        const FunctionTemplate f = function_templates[earlier];
        const Entity old = entity_table[f.entity];
        if (f.definition && defines) {
            /* [basic.def.odr]/1: "No translation unit shall contain more
               than one definition of any ... template": claimed when the
               two are written alike but for their template parameters'
               names ([temp.over.link]/5, CWG116); an enable_if condition,
               a lambda or an alias template found equivalent otherwise
               is not */
            if (template_parameters_renamed(f.declaration, n))
                return ill_formed(n,
                                  "a second definition of a function "
                                  "template",
                                  "basic.def.odr");
            return ill_formed(n, "a second definition of a function template",
                              "basic.def.odr");
        }
        /* (default arguments of one declaration, which the other's
           declarator the specializations are made from has not; one that
           adds none and defines nothing leaves that declarator) */
        /* (the exception: after friend declarations alone, which name
           none ([dcl.fct.default]/4), the definition's are the template's,
           its declarator the one specializations are made from) */
        bool first_defaults = defaults && defines && f.friend_declaration &&
                              !f.hidden_friend && !f.default_arguments &&
                              !f.definition && !s.friend_;
        /* [dcl.fct.default]/4: only a function that is no template gains
           default arguments in a later declaration (cwg15) */
        if (defaults && !first_defaults && !f.friend_declaration &&
            !f.hidden_friend && !s.friend_)
            return ill_formed(n,
                              "default arguments cannot be added to a "
                              "function template already declared",
                              "dcl.fct.default");
        bool refused =
            (defaults && !first_defaults) ||
            (f.default_arguments && (f.hidden_friend || f.friend_declaration));
        if (refused)
            return not_supported_because(
                n, "dcl.fct.default",
                "a redeclared function template with default arguments");
        /* (equivalent_template: the same template-head and function
           type) */
        if (old.enclosing != outer || old.constexpr_ != s.constexpr_ ||
            (s.static_ && old.linkage_of_name != Entity::Linkage::Internal))
            return not_supported_because(
                n, "temp.over.link",
                "a redeclaration with a different scope, constexpr or linkage");
        /* [except.spec]/4 */
        VTRY(compatible,
             compatible_exceptions(m.id, declared_of(f.entity),
                                   resolved_exceptions(m.exceptions, type,
                                                       attributes.gnu_flags)));
        /* different names: the definition's are the ones its body uses
           (instantiate_definition binds the template's own), so a
           definition takes the record's parameters; a declaration leaves
           them ([temp.over.link]/6: names do not matter) */
        const bool renamed = renames_parameters(f, first);
        /* [dcl.inline]/5: an inline declaration after the definition is
           ill-formed; one before it makes the template inline */
        if (s.inline_ && !old.inline_ && f.definition)
            return not_supported_because(n, "dcl.inline",
                                         "an inline redeclaration after a "
                                         "function template's definition");
        if (s.inline_)
            entity_table[f.entity].inline_ = true;
        entity_table.add_declaration(f.entity, n);
        last_function_template = earlier;
        /* [ext:gnu_attributes] used, on any declaration */
        if (attributes.gnu_flags.has(GnuFlag::Used))
            function_templates[earlier].gnu_flags |= GnuFlag::Used;
        /* [ext:gnu_attributes] unavailable on a redeclaration holds for the
           specializations instantiated from now on */
        if (attributes.gnu_flags.has(GnuFlag::Unavailable))
            function_templates[earlier].gnu_flags |= GnuFlag::Unavailable;
        if (first_defaults)
            function_templates[earlier].default_arguments =
                hold_template_defaults(earlier.number());
        /* [temp.param]/10: the default template-arguments of the
           declarations merge */
        if (!(defines && renamed)) {
            VTRY(merged_defaults, redeclared_template_defaults(
                                      n, function_templates[earlier], first,
                                      static_cast<bool>(f.definition), false));
        }
        if (!s.friend_) {
            function_templates[earlier].hidden_friend = false;
            function_templates[earlier].friend_declaration = false;
        }
        if (defines) {
            if (renamed) {
                VTRY(merged,
                     merge_template_defaults(n, f.first_parameter, first,
                                             f.parameter_count, false));
            }
            FunctionTemplate &record = function_templates[earlier];
            record.declaration = n;
            record.definition = definition;
            record.declarator = definition;
            record_written_parameter_names(record, function_parameters);
            if (renamed) {
                /* [temp.explicit]/10: an explicit instantiation
                   declaration (extern template) before the definition made
                   specializations whose scope binds the first
                   declaration's parameter names; the definition's names,
                   which its body uses, are bound to the same arguments */
                bind_renamed_parameters(f, first);
                record.first_parameter = first;
                entity_table[f.entity].type = type;
            }
            entity_table[f.entity].defined = true;
        }
        return AnalysisResult::WellFormed;
    }
    FunctionTemplate record =
        new_template(name, scope_at(outer), n, index, first, parameters.size());
    record.gnu_flags = attributes.gnu_flags;
    record.unanalysed_enable_if = enable_ifs_unanalysed != 0;
    record.enable_if = attributes.enable_if;
    record.hidden_friend = s.friend_ && defines;
    record.abi_tag = attributes.abi_tag;
    record.default_arguments = defaults;
    sema::Declared t = declared_of(record.entity);
    entity_table[t].type = type;
    entity_table[t].defined = defines;
    entity_table[t].exceptions =
        resolved_exceptions(m.exceptions, type, attributes.gnu_flags);
    entity_table[t].inline_ = s.inline_;
    entity_table[t].constexpr_ = s.constexpr_;
    entity_table[t].immediate = s.consteval_;
    /* [over.oper]: an operator function template's specializations are
       operator functions (named by the operator: [abi:mangling-operator]) */
    entity_table[t].operator_function = m.operator_function;
    entity_table.set(entity_table[t], &EntityDetails::implemented,
                     m.implemented);
    /* [basic.link]/3.1: a function template declared static has internal
       linkage */
    if (s.static_)
        entity_table[t].linkage_of_name = Entity::Linkage::Internal;
    if (defines)
        record.definition = definition;
    record.declarator = definition;
    /* the name: hold_names binds a fresh one; one it finds bound already
       declares something else too (an overload, another template), which
       calls of it need [over.match.funcs] for */
    /* the functions of the scope the name denotes ([over.pre]/1), which a
       call of the name weighs against the template's specializations
       ([temp.over]/1): the name is held by an entity of its own, the
       functions kept */
    OwnedArray<sema::Function> functions;
    /* (a scope with a using-directive, an inline namespace's among them,
       or names not known: lookup of the name finds more than the
       scope's own declarations, [namespace.udir]/2, unless no namespace
       the directives nominate declares it or has directives of its own) */
    bool own = !entity_table[outer].unknown_names;
    /* (a nominated namespace's own directives lead on: an inline namespace
       within an inline namespace is no reason by itself, only a namespace
       reached that declares the name or has names not known) */
    /* (the scope's inline namespace set is no reason either:
       [namespace.def]/7 "Members of an inline namespace can be used in most
       respects as though they were members of the enclosing namespace", and
       a call of the name gathers the set's templates and functions,
       function_template_overloads and inline_set_functions) */
    if (own && entity_table[outer].has_using_directive) {
        OwnedArray<sema::Scope> reached;
        OwnedArray<bool> inline_set;
        reached.append(scope_at(outer));
        inline_set.append(true);
        for (size_t i = 0; own && i < reached.size(); i++) {
            if (!entity_table[reached[i]].has_using_directive)
                continue;
            for (const UsingDirectiveRecord &u : using_directives) {
                if (scope_at(u.scope) != reached[i])
                    continue;
                bool seen = false;
                for (sema::Scope r2 : reached)
                    if (r2 == scope_at(u.nominated))
                        seen = true;
                if (seen)
                    continue;
                const Entity &nominated = entity_table[u.nominated];
                bool member = inline_set[i] && nominated.inline_ &&
                              scope_at(nominated.enclosing) == reached[i];
                reached.append(scope_at(u.nominated));
                inline_set.append(member);
                /* (a nominated namespace that declares the name too is
                   another scope's set, which lookup of a call gathers
                   beside this one: [namespace.udir]/2, [over.match.funcs];
                   LLVM's using namespace sampleprof beside its own
                   operator<< templates) */
                if (nominated.unknown_names)
                    own = false;
            }
        }
    }
    /* [namespace.def]/7: the templates function_template_overloads adds
       from an inline namespace of the scope (or of the scope's enclosing
       namespace) are another scope's declarations, held by that scope's
       name: they join calls of this one by lookup ([namespace.udir]/2), and
       what this declaration does to the scope's own set leaves them */
    OwnedArray<TemplateRef> local;
    for (TemplateRef g : group) {
        bool held_here = false;
        for (Optional<sema::Declared> h = prior; h;
             h = declared_or_none(entity_table[h].details().using_shadow_of))
            if (function_templates[g].name == index_of(h))
                held_here = true;
        if (held_here)
            local.append(g);
    }
    /* [namespace.udecl]/14: a function template may overload a function a
       using-declaration brought into the namespace (<cctype>'s isalnum
       before <locale>'s) */
    bool used_here = is_namespace(declared_or_none(outer)) &&
                     entity_table.bound_by_using(outer, name);
    if (prior && local.empty() && own &&
        entity_table[prior].kind == Entity::Kind::Function &&
        (used_here || (entity_table[prior].enclosing == outer &&
                       !entity_table.bound_by_using(outer, name))) &&
        !entity_table[prior].nonstatic_member) {
        overload_set(function_or_none(index_of(prior)), functions);
        prior = declared_or_none(make_held_name(name, scope_at(outer)));
        entity_table.bind(outer, name, prior.value());
    }
    size_t before = entity_table.size();
    /* (another function template of the name, group, keeps it: the
       name's templates are overloaded, [temp.over]) */
    /* (an operator function template is followed: operator expressions
       find it, over.match.oper) */
    Optional<sema::Declared> held = scope_at(outer).bound(name);
    /* [basic.scope.hiding]/2: a class or enumeration name of the scope
       and a function template's name declared in it, in either order: the
       template's name hides it, as a function's does */
    const Optional<sema::Declared> hidden =
        scope_at(outer).hideable_type_name(name);
    if (hidden)
        held = {};
    if (!held) {
        held = declared_or_none(make_held_name(name, scope_at(outer)));
        entity_table.bind(outer, name, held.value());
        if (hidden)
            declaration_of(held.value()).declare_hidden_type(hidden.value());
    }
    record.name = index_of(held);
    bool overload = (!local.empty() || !functions.empty()) && own &&
                    held == prior &&
                    entity_table[held].kind == Entity::Kind::None;
    if (overload)
        for (sema::Function f : functions) {
            TemplateNameFunction x;
            x.name = index_of(held);
            x.function = function_of(f);
            template_name_functions.append(x);
        }
    for (TemplateRef g : local)
        function_templates[g].unusable = !overload;
    if (!overload && (index_of(held).index() < before ||
                      entity_table[held].kind != Entity::Kind::None)) {
        record.unusable = true;
        for (FunctionTemplate &other : function_templates)
            if (other.name == index_of(held))
                other.unusable = true;
    }
    record_written_parameter_names(record, function_parameters);
    const sema::Template made = new_template(record);
    last_function_template = made.ref();
    if (defaults)
        hold_template_defaults(last_function_template.number());
    return AnalysisResult::WellFormed;
}

/*
 * [temp.names]/1 with [over.over]/2: a template-id naming one function
 * template whose template arguments are all explicit, not called: the one
 * specialization ([temp.arg.explicit]/4: "if all of the template arguments
 * can be deduced or obtained from default template-arguments, they may all
 * be omitted"; here none is), a function the expression names.  Several
 * templates of the name, or arguments left to deduce from a target type,
 * are [over.over]'s.
 */
AnalysisResult
SemanticAnalysis::function_template_id_value(SyntaxRef n, TemplateRef ft,
                                             ExpressionMeaning &m)
{
    TokenIndex name = 0;
    TemplateRef found = 0;
    bool qualified = false;
    OwnedArray<TemplateArgument> specified;
    VTRY(parts, template_callee_parts(n, name, found, specified, qualified));
    if (name && name == overload_target_token) {
        /* [over.over]: the specialization template_id_for_target chose */
        overloaded_written.clear();
        overloaded_written_expansion.clear();
        overloaded_written_at = 0;
        size_t uses_before = name_uses.size();
        AnalysisResult named =
            named_entity(name, declared_of(overload_target_choice), m);
        name_uses.resize(uses_before);
        return named;
    }
    for (const TemplateArgument &a : specified)
        if (made_of_template_parameter(type_table, a.type) ||
            a.template_entity || a.kind == TemplateArgument::KindT::Pack)
            return not_supported_because(
                n, "temp.dep",
                "a function template-id with dependent or pack arguments");
    /* ([temp.arg.explicit]/9: the arguments of a pack are one pack, which
       template_candidates makes) */
    bool has_pack = false;
    for (uint32_t i = 0; i < function_templates[ft].parameter_count; i++)
        if (template_parameter_is_pack(function_templates[ft].first_parameter +
                                       i))
            has_pack = true;
    if (found != ft || overloaded_written_at || has_pack ||
        specified.size() != function_templates[ft].parameter_count) {
        /* [over.over]: the templates of the name whose arguments are all
           written or defaulted, less those substitution rejects
           ([temp.deduct]/8): one specialization left is the one named */
        OwnedArray<SyntaxElement> written;
        OwnedArray<bool> expansion;
        SyntaxRef written_at = overloaded_written_at;
        for (SyntaxElement a : overloaded_written)
            written.append(a);
        for (bool x : overloaded_written_expansion)
            expansion.append(x);
        /* (the written arguments template_callee_parts kept for a call's
           template_call: no call follows) */
        overloaded_written.clear();
        overloaded_written_expansion.clear();
        overloaded_written_at = 0;
        const char *none = "a function template-id naming no single "
                           "specialization here";
        if (!found)
            return not_supported_because(n, "over.over", none);
        OwnedArray<TemplateRef> group;
        function_template_overloads(
            declared_or_none(function_templates[found].name), group);
        for (TemplateRef g : group)
            if (entity_table[function_templates[g].entity].nonstatic_member)
                return not_supported_because(n, "over.over", none);
        OwnedArray<OverloadCandidate> candidates;
        OwnedArray<uint32_t> first;
        OwnedArray<TemplateArgument> all;
        QualifiedType no_target;
        if (written_at) {
            VTRY(made, template_candidates(n, group, {}, candidates, first, all,
                                           written, written_at, none_value,
                                           expansion, no_target));
        } else {
            VTRY(made, template_candidates(n, group, {}, candidates, first, all,
                                           none_value, 0, specified, none_value,
                                           no_target));
        }
        if (candidates.size() > 1 && name == several_specializations_at)
            several_specializations_seen = true;
        if (candidates.size() != 1)
            return not_supported_because(n, "over.over", none);
        Optional<sema::Declared> chosen;
        VTRY(made,
             instantiate(
                 n,
                 template_name_of(
                     function_templates[candidates[0].template_index].entity),
                 all.data() + first[0], all.size() - first[0], chosen));
        size_t uses_before = name_uses.size();
        AnalysisResult named = named_entity(name, chosen.value(), m);
        name_uses.resize(uses_before);
        return named;
    }
    Optional<sema::Declared> e;
    VTRY(r, instantiate(n, template_name_of(function_templates[ft].entity),
                        specified.data(), specified.size(), e));
    size_t uses_before = name_uses.size();
    AnalysisResult named = named_entity(name, e.value(), m);
    name_uses.resize(uses_before);
    return named;
}

uint32_t SemanticAnalysis::hold_template_defaults(uint32_t template_index)
{
    uint32_t i = 0;
    for (const ParameterMeaning &p : function_parameters) {
        if (p.default_argument)
            template_default_arguments.append({.template_index = template_index,
                                               .parameter = i,
                                               .argument = p.default_argument});
        i++;
    }
    uint32_t count = 0;
    for (const TemplateDefaultArgument &d : template_default_arguments)
        if (d.template_index == template_index)
            count++;
    return count;
}

/* whether a lambda-expression is written in d outside its function body
   and its default arguments, which are no part of the signature */
bool SemanticAnalysis::writes_lambda(SyntaxRef d)
{
    OwnedArray<SyntaxElement> pending;
    pending.append(SyntaxElement(d));
    while (!pending.empty()) {
        SyntaxElement x = pending.back();
        pending.resize(pending.size() - 1);
        if (x.is_token() || x.is(SyntaxKind::FunctionBody) ||
            x.is(SyntaxKind::CompoundStatement) ||
            x.is(SyntaxKind::FunctionTryBlock))
            continue;
        /* (a lambda in an exception specification makes no other
           signature; one in a noexcept operator elsewhere does) */
        if (x.is(SyntaxKind::NoexceptSpecifier))
            continue;
        if (x.is(SyntaxKind::LambdaExpression))
            return true;
        bool parameter = x.is(SyntaxKind::ParameterDeclaration) ||
                         x.is(SyntaxKind::TypeParameter);
        for (SyntaxElement child : x.elements()) {
            if (parameter && child.is(PreprocessingOpOrPunc::Equal))
                break;
            pending.append(child);
        }
    }
    return false;
}

/*
 * [temp.over.link]/5: whether two function template definitions a and b
 * (template-declarations) are written token for token alike up to their
 * function bodies, an identifier first written in a's template-head
 * standing for the one at its place in b's throughout; none with [ ]
 * (a lambda-expression, distinct in each)
 */
bool SemanticAnalysis::template_parameters_renamed(SyntaxRef a, SyntaxRef b)
{
    auto body = [](SyntaxRef d) -> TokenIndex {
        SyntaxElement declaration = last_element(d.elements());
        if (!declaration.is(SyntaxKind::FunctionDefinition))
            return {};
        return last_element(declaration.elements()).first_token();
    };
    TokenIndex a_end = body(a), b_end = body(b);
    TokenIndex a_head = last_element(a.elements()).first_token();
    TokenIndex b_head = last_element(b.elements()).first_token();
    if (!a_end || !b_end ||
        a_end - a.first_token() != b_end - b.first_token() ||
        a_head - a.first_token() != b_head - b.first_token())
        return false;
    /* the names a's parameter-declarations declare */
    OwnedArray<TokenIndex> declared;
    OwnedArray<SyntaxElement> pending;
    pending.append(SyntaxElement(a));
    while (!pending.empty()) {
        SyntaxElement node = pending.back();
        pending.resize(pending.size() - 1);
        if (node.is_token() || node.is(SyntaxKind::FunctionBody))
            continue;
        if (node.is(SyntaxKind::ParameterDeclaration)) {
            for (SyntaxElement child : node.elements(1)) {
                TokenIndex id = declarator_id(child);
                if (id)
                    declared.append(id);
            }
        }
        for (SyntaxElement child : node.elements())
            pending.append(child);
    }
    OwnedArray<uint32_t> from, to;
    for (uint32_t i = 0; a.first_token() + i < a_end; i++) {
        TokenIndex x = a.first_token() + i, y = b.first_token() + i;
        if (tokens[x].kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(tokens[x].op_or_punc) ==
                PreprocessingOpOrPunc::LeftBracket &&
            x + 1 < a_end &&
            tokens[x + 1].kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(tokens[x + 1].op_or_punc) ==
                PreprocessingOpOrPunc::RightBracket &&
            x + 2 < a_end &&
            /* (a lambda's, not an array parameter's T[]) */
            (is_operator(tokens[x + 2], PreprocessingOpOrPunc::LeftBrace) ||
             is_operator(tokens[x + 2],
                         PreprocessingOpOrPunc::LeftParenthesis)))
            return false;
        if (tokens[x].kind == TokenKind::Identifier &&
            tokens[y].kind == TokenKind::Identifier) {
            uint32_t xi = tokens.identifier(x), yi = tokens.identifier(y);
            bool mapped = false;
            for (size_t k = 0; k < from.size(); k++) {
                if (from[k] == xi || to[k] == yi) {
                    if (from[k] != xi || to[k] != yi)
                        return false;
                    mapped = true;
                }
            }
            if (mapped)
                continue;
            /* a new name pair only in the template-head, or a function
               parameter's where it is declared */
            bool parameter = false;
            for (TokenIndex name : declared)
                parameter = parameter || name == x;
            if (xi != yi && x >= a_head && !parameter)
                return false;
            if (xi != yi) {
                from.append(xi);
                to.append(yi);
            }
            continue;
        }
        /* [dcl.type.elab]/3: before the body a class-key is an
           elaborated-type-specifier's, where struct and class name the
           same class */
        bool x_key =
            syntax_parser.keyword_of(tokens[x]) == StandardKeyword::Struct ||
            syntax_parser.keyword_of(tokens[x]) == StandardKeyword::Class;
        bool y_key =
            syntax_parser.keyword_of(tokens[y]) == StandardKeyword::Struct ||
            syntax_parser.keyword_of(tokens[y]) == StandardKeyword::Class;
        if (x_key && y_key)
            continue;
        if (!same_token_spelling(x, y))
            return false;
    }
    return true;
}

} // namespace cplusplus
