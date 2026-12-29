/*
 * base-clause.cpp: [class.derived] Derived classes: the base-clause of a
 * class-head ([class.pre]).
 *
 *     base-clause:
 *         : base-specifier-list
 *
 *     base-specifier-list:
 *         base-specifier ..._opt
 *         base-specifier-list , base-specifier ..._opt
 *
 * [class.derived]/2: "The class-or-decltype shall denote a (possibly
 * cv-qualified) class type that is not an incompletely defined class";
 * /1: "Unless redeclared in the derived class, members of a base class are
 * also considered to be members of the derived class."  A base the parser
 * knows (a class it has read the member-specification of) is searched
 * after the derived class's own region; of another base nothing is known,
 * and a name not found in the class is unknown, as before.
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::base_clause(ScopeIndex derived)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* : */
    if (!comma_list(SyntaxKind::BaseSpecifierList,
                    [this, derived] { base_specifier(derived); }))
        return 0;
    return finish_node(SyntaxKind::BaseClause, mark, first);
}

/*
 *     base-specifier:
 *         attribute-specifier-seq_opt class-or-decltype
 *         attribute-specifier-seq_opt virtual access-specifier_opt class-or-decltype
 *         attribute-specifier-seq_opt access-specifier virtual_opt class-or-decltype
 *
 * A class-or-decltype alone passes through.
 */
NodeIndex Parser::base_specifier(ScopeIndex derived)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    auto access = [&] {
        return accept(StandardKeyword::Private) ||
               accept(StandardKeyword::Protected) ||
               accept(StandardKeyword::Public);
    };
    if (accept(StandardKeyword::Virtual))
        access();
    else if (access())
        accept(StandardKeyword::Virtual);
    /* class-or-decltype: a class template's name without a
       template-argument-list is a type-name only as the injected-class-name
       in its own scope ([temp.local]/1); a placeholder for a deduced class
       type is no base ([dcl.type.class.deduct]/2) */
    if (at_identifier() && !at(PreprocessingOpOrPunc::Less, 1) &&
        !at(PreprocessingOpOrPunc::ColonColon, 1)) {
        ScopeIndex found = 0;
        if (names.lookup_unqualified(tokens.identifier(position), found) ==
                NameKind::TemplateName &&
            !(found && names.encloses_current(found)))
            return violates("a template-argument-list after a class "
                            "template's name in a base-specifier",
                            "class.derived", position);
    }
    uint64_t before = names.dependent_found;
    ScopeIndex base = 0;
    TokenIndex name_first = position;
    class_or_decltype(&base);
    if (failed())
        return 0;
    bool concrete = names.dependent_found == before;
    /* [class.derived]/2, [class.mem]/6: the class's own name, in a template
       definition too (a simple-template-id may name another
       specialization, so only a name alone) */
    if (base && base == derived && position == name_first + 1 &&
        names.within_template())
        return violates("a class-name in a base-specifier shall not denote "
                        "the incompletely defined class it belongs to",
                        "class.derived", name_first);
    /* [temp.dep.type]/4: "A dependent base class is a base class that is a
       dependent type and is not the current instantiation." */
    bool dependent =
        !concrete && names.within_template() && !names.encloses_current(base);
    if (base)
        names.add_base(derived, base, concrete, dependent);
    if (!base && !concrete)
        names.set_dependent_base(derived);
    if (!base && position == name_first + 1 &&
        tokens[name_first].kind == TokenKind::Identifier)
        record_default_base(derived, name_first);

    /* [class.member.lookup]: the specialization M<C> of such a template has
       C's members; the parser does not instantiate, so the classes its
       arguments name are searched */
    /* a base the parser cannot resolve to a class (an alias template's
       specialization: FixedInputValueNodeT<3, StringSlice> for
       FixedInputNodeTMixin<3, ValueNode, StringSlice>), or one derived from
       a dependent base: the classes among its arguments are searched too */
    if (!base || names.has_unresolved_base(base)) {
        add_argument_bases(derived, name_first, concrete);
        for (const DefaultBase &d : default_bases)
            if (d.primary == base && base)
                names.add_base(derived, d.argument, concrete);
        names.set_unknown_base(derived);
    }
    if (pending.size() == mark + 1)
        return 0;
    return finish_node(SyntaxKind::BaseSpecifier, mark, first);
}

/* `derived` has the type-parameter at `first` as its base */
void Parser::record_default_base(ScopeIndex derived, TokenIndex first)
{
    OwnedArray<ScopeIndex> classes;
    for (size_t i = default_types.size(); i-- > 0;) {
        const DefaultType type = default_types[i];
        if (type.name != tokens.identifier(first))
            continue;
        collect_argument_classes(type.first, type.end, classes, true);
        break;
    }
    for (ScopeIndex each : classes)
        default_bases.append({.primary = derived, .argument = each});
}

void Parser::add_argument_bases(ScopeIndex derived, TokenIndex first,
                                bool concrete)
{
    OwnedArray<ScopeIndex> classes;
    collect_argument_classes(first, position, classes);
    for (ScopeIndex each : classes)
        names.add_base(derived, each, concrete);
}

/* (the declaration is read again where a class body is, [class.mem]/6) */
void Parser::record_alias_arguments(uint32_t name, ScopeIndex region,
                                    NodeIndex type)
{
    if (!region || !type || names.kind_of(region) != ScopeKind::Class ||
        !names.has_unresolved_base(region))
        return;
    OwnedArray<ScopeIndex> classes;
    collect_argument_classes(tree[type].first_token, tree[type].end_token,
                             classes);
    for (ScopeIndex each : classes) {
        bool known = false;
        for (const AliasArgument &a : alias_arguments)
            known = known || (a.name == name && a.primary == region &&
                              a.argument == each);
        if (!known)
            alias_arguments.append(
                {.name = name, .primary = region, .argument = each});
    }
}

void Parser::collect_argument_classes(TokenIndex first, TokenIndex end,
                                      OwnedArray<ScopeIndex> &classes,
                                      bool outermost)
{
    const TokenIndex here = position;
    bool arguments = false;
    /* [basic.lookup.qual]: a qualified name (AA::PointerInfo::State) is
       followed through its nested-name-specifier, and what it names is
       searched as an unqualified one is */
    ScopeIndex qualifier = {};
    bool qualified = false;
    /* only the base's own arguments: a class named inside one of them
       (Decl in Checker<check::ASTDecl<Decl>>) is no base of the
       specialization, whose bases are its arguments at most (a pack
       expansion of its parameters: class Checker : CHECKs...) */
    int depth = 0;
    /* the deepest argument list searched: an argument that is itself a
       specialization of a template with a base the parser cannot resolve
       (StateWrapper<BooleanState, AbstractAttribute>, whose bases are its
       parameters, as IRAttribute<K, StateWrapper<...>, AANoUnwind>'s base)
       has its own arguments searched as well */
    int searched = 1;
    for (position = first; position < end; position++) {
        if (at(PreprocessingOpOrPunc::Less)) {
            arguments = true;
            qualified = false;
            depth++;
            continue;
        }
        if (at(PreprocessingOpOrPunc::Greater) ||
            at(PreprocessingOpOrPunc::GreaterGreater)) {
            if (at(PreprocessingOpOrPunc::Greater))
                depth--;
            else
                depth -= 2;
            if (searched > depth && depth >= 1)
                searched = depth;
            continue;
        }
        if (depth > searched || (arguments && depth < 1))
            continue;
        if (at(PreprocessingOpOrPunc::ColonColon) && !qualified)
            qualifier = {};
        if (!at_identifier()) {
            if (!at(PreprocessingOpOrPunc::ColonColon))
                qualified = false;
            continue;
        }
        bool nested = at(PreprocessingOpOrPunc::ColonColon, 1);
        ScopeIndex found = 0;
        NameKind kind = NameKind::NotDeclared;
        if (!qualified)
            kind = names.lookup_unqualified(tokens.identifier(position), found);
        else if (qualifier)
            kind = names.lookup_qualified(qualifier,
                                          tokens.identifier(position), found);
        if (nested) {
            /* (the next component is looked up in this one's scope) */
            qualified = true;
            qualifier = found;
            if (kind == NameKind::NotDeclared)
                qualifier = {};
            continue;
        }
        qualified = false;
        if ((kind == NameKind::TypeName || kind == NameKind::TemplateName) &&
            found && names.kind_of(found) == ScopeKind::Class) {
            if (kind == NameKind::TypeName && names.has_unresolved_base(found))
                for (const AliasArgument &a : alias_arguments)
                    if (a.name == tokens.identifier(position) &&
                        a.primary == found)
                        classes.append(a.argument);
            /* (outside the arguments is the specialization itself) */
            if (!depth && !outermost)
                continue;
            classes.append(found);
            if (kind == NameKind::TemplateName && depth == searched &&
                at(PreprocessingOpOrPunc::Less, 1) &&
                names.has_unresolved_base(found))
                searched = depth + 1;
        }
    }
    position = here;
}

/*
 *     class-or-decltype:
 *         nested-name-specifier_opt type-name
 *         nested-name-specifier template simple-template-id
 *         decltype-specifier
 *
 * [class.derived]/2: "lookup for the
 * component name of the type-name or simple-template-id is type-only": the
 * name is a type-name whatever else it could name, so it is not looked up
 * as an expression's would be.  A type-name alone passes through.
 */
NodeIndex Parser::class_or_decltype(ScopeIndex *region)
{
    *region = 0;
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(StandardKeyword::Decltype) &&
        !at(PreprocessingOpOrPunc::ColonColon, group_end(1)))
        return decltype_specifier();
    ScopeIndex scope = 0;
    bool known = false;
    NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    bool template_keyword = qualifier && accept(StandardKeyword::Template);
    if (!at_identifier())
        return expected("a class-name", "class.derived");
    uint32_t name = tokens.identifier(position);
    size_t id_mark = begin_node();
    TokenIndex id_first = position;
    add_token();
    ScopeIndex found = 0;
    NameKind kind = NameKind::NotDeclared;
    if (!qualifier)
        kind = names.lookup_unqualified(name, found);
    else if (known)
        kind = names.lookup_qualified(scope, name, found);
    /* (a name no declaration has is analysis's to diagnose, [impl.clang]
       "no template named": no comparison stands here) */
    bool undeclared_template = kind == NameKind::NotDeclared && !qualifier &&
                               at(PreprocessingOpOrPunc::Less) &&
                               undeclared_for_certain(name, true);
    /* (a member of a base that the parser cannot look into, too: a type is
       named here, which nothing but its arguments follows with a <) */
    if (at(PreprocessingOpOrPunc::Less) &&
        (template_keyword || is_template_kind(kind) || undeclared_template ||
         (qualifier && (!known || kind == NameKind::NotDeclared)))) {
        template_id_rest(id_mark, id_first, SyntaxKind::SimpleTemplateId);
        if (failed())
            return 0;
        /* a specialization's members are the primary template's, as far
           as the parser knows them */
        if (kind == NameKind::TemplateName && found &&
            names.kind_of(found) == ScopeKind::Class) {
            *region = found;
            /* [temp.expl.spec]/7: an explicit specialization has its own
               members: those of the one these arguments name */
            for (size_t i = specialization_regions.size(); i-- > 0;) {
                const SpecializationRegion &r = specialization_regions[i];
                if (r.primary == found &&
                    same_template_id(r, id_first, position)) {
                    *region = r.region;
                    break;
                }
            }
        }
        if (!qualifier)
            return 0;
        return finish_node(SyntaxKind::ClassOrDecltype, mark, first);
    }
    if (template_keyword)
        return expected("a simple-template-id after template", "class.derived");
    /* [class.derived]/2: a class-or-decltype names a class (a
       mem-initializer-id a class or member, [class.base.init]/2): a name
       lookup does not find may be declared where the parser kept the
       tokens, so the declaration is a later step's */
    /* a member of a base the parser does not know (a class template whose
       base is a built-in, a dependent base): it is in the class's scope
       for the semantic analysis, as after the nested-name-specifiers of an
       expression (nested_name_specifier) */
    bool in_class =
        qualifier && known && names.kind_of(scope) == ScopeKind::Class;
    /* (a mem-initializer-id: the identifier, which the analysis finds
       no member or base by, [class.base.init]/2) */
    if (kind == NameKind::NotDeclared && !qualifier && in_mem_initializer_id &&
        (at(PreprocessingOpOrPunc::LeftParenthesis) ||
         at(PreprocessingOpOrPunc::LeftBrace)))
        return NodeIndex{};
    /* (one no declaration has, where no dependent base can supply it: no
       reading makes it a class-name, [impl.clang] "no template named",
       "unknown class name") */
    if (kind == NameKind::NotDeclared && !qualifier && !in_mem_initializer_id &&
        undeclared_for_certain(name, true) &&
        (undeclared_template || !at(PreprocessingOpOrPunc::Less)))
        return NodeIndex{};
    if (kind == NameKind::NotDeclared && (!qualifier || known) && !in_class)
        return expected("a class-name", "class.derived");
    if ((kind == NameKind::TypeName || kind == NameKind::TemplateName) &&
        found && names.kind_of(found) == ScopeKind::Class)
        *region = found;
    if (!qualifier)
        return 0;
    return finish_node(SyntaxKind::ClassOrDecltype, mark, first);
}

} // namespace cplusplus

} // extern "C++"
