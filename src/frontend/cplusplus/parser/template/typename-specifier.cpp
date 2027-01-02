/*
 * typename-specifier.cpp: [temp.res] Name resolution.
 *
 *     typename-specifier:
 *         typename nested-name-specifier identifier
 *         typename nested-name-specifier template_opt simple-template-id
 *
 * [temp.res]/2: "A name used in a template declaration or definition and
 * that is dependent on a template-parameter is assumed not to name a type
 * unless the applicable name lookup finds a type name or the name is
 * qualified by the keyword typename."  [temp.names]/4: in a
 * typename-specifier "a < token is always assumed to introduce a
 * template-argument-list".  Which names are assumed to name a type without
 * typename ([temp.res]/4-5) is decided where they are
 * (decl_specifier_facts::implicit_typename, parser::type_id_only).
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::typename_specifier()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* typename */
    ScopeIndex scope = 0;
    bool known = false;
    NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    if (!qualifier) {
        /* typename before another decl-specifier: Microsoft's extension,
           P9's */
        const ImplementationDefinedBehavior &b = tokens.files.behavior;
        if (b.microsoft_extensions || b.microsoft_compatibility)
            return beyond_this_step();
        return expected("a nested-name-specifier after typename", "temp.res");
    }
    bool template_keyword = accept(StandardKeyword::Template);
    if (!at_identifier())
        return expected("an identifier after the nested-name-specifier",
                        "temp.res");
    size_t name_mark = begin_node();
    TokenIndex name_first = position;
    add_token();
    /* a < after a name the parser can look up begins a
       template-argument-list when the name is a template's; after a
       dependent nested-name-specifier clang requires template ([temp.names]
       /4 of C++20; P1787R6 later assumes it) */
    bool arguments = template_keyword;
    /* what a name the parser can look up names: a typedef-name of this
       type names its members too (typedef typename std::list<V> List;) */
    ScopeIndex region = 0;
    if (known)
        names.lookup_qualified(scope, tokens.identifier(name_first), region);
    if (!arguments && at(PreprocessingOpOrPunc::Less)) {
        /* (a name not found may be a partial specialization's member) */
        NameKind kind = NameKind::NotDeclared;
        if (known)
            kind = names.lookup_qualified(scope, tokens.identifier(name_first));
        arguments = kind == NameKind::NotDeclared || is_template_kind(kind);
    }
    if (arguments && at(PreprocessingOpOrPunc::Less)) {
        template_id_rest(name_mark, name_first, SyntaxKind::SimpleTemplateId);
        if (failed())
            return 0;
    } else if (template_keyword) {
        return expected("a simple-template-id after template", "temp.res");
    }
    /* the type is one the parser cannot look into: a dependent one, as far
       as what follows is concerned */
    names.dependent_found++;
    last_type_region = region;
    return finish_node(SyntaxKind::TypenameSpecifier, mark, first);
}

} // namespace cplusplus

} // extern "C++"
