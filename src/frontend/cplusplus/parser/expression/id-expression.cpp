/*
 * id-expression.cpp: [expr.prim.id] Names: the id-expression of an
 * expression, the declarator-id of [dcl.decl] and the
 * nested-name-specifier of [expr.prim.id.qual].
 *
 *     id-expression:
 *         unqualified-id
 *         qualified-id
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * [expr.prim.id.qual]:
 *
 *     nested-name-specifier:
 *         ::
 *         type-name ::
 *         namespace-name ::
 *         decltype-specifier ::
 *         nested-name-specifier identifier ::
 *         nested-name-specifier template_opt simple-template-id ::
 *
 * Whether a name before '::' is a type-name or a namespace-name is the
 * lookup's ([basic.lookup.qual]/1: "lookup of the name preceding that ::
 * considers only namespaces, types, and templates whose specializations are
 * types").  *scope is the namespace or class the specifier names; *known
 * is false once it names a type whose members the parser does not know (an
 * enumeration, a typedef-name, a class it has no member-specification of,
 * a member of an unknown base); so it is after decltype-specifier ::
 * ([expr.prim.id.qual]/1: "The type denoted by a decltype-specifier in a
 * nested-name-specifier shall be a class or enumeration type").
 * simple-template-id :: is P7's.
 */
bool Parser::nested_name_specifier_follows(unsigned ahead)
{
    if (at(PreprocessingOpOrPunc::ColonColon, ahead))
        return true;
    if (!at_identifier(ahead))
        return false;
    if (at(PreprocessingOpOrPunc::ColonColon, ahead + 1))
        return true;
    if (!at(PreprocessingOpOrPunc::Less, ahead + 1))
        return false;
    /* (a name found nowhere: as nested_component_length) */
    const uint32_t name = tokens.identifier(position + ahead);
    NameKind kind = names.lookup_unqualified(name);
    if (!is_template_kind(kind) && (kind != NameKind::NotDeclared ||
                                    !names.declared_as_member_template(name)))
        return false;
    unsigned end = angle_group_end(ahead + 1);
    return end && at(PreprocessingOpOrPunc::ColonColon, end);
}

/*
 * One component of a nested-name-specifier at the current token, before
 * its '::': template_opt identifier or template_opt simple-template-id.
 * Its length in tokens, or 0 when it is none.  A '<' after the name begins
 * a template-argument-list when [temp.names]/2-4 say so (names_template;
 * after a dependent specifier only after template).
 */
static unsigned nested_component_length(Parser &p, bool qualified, bool known,
                                        ScopeIndex scope, bool *arguments,
                                        bool *template_keyword)
{
    unsigned i = 0;
    *template_keyword = false;
    *arguments = false;
    if (qualified && p.at(StandardKeyword::Template)) {
        *template_keyword = true;
        i = 1;
    }
    if (!p.at_identifier(i))
        return 0;
    if (p.at(PreprocessingOpOrPunc::ColonColon, i + 1))
        return i + 1;
    if (!p.at(PreprocessingOpOrPunc::Less, i + 1))
        return 0;
    bool names = *template_keyword;
    bool found = false;
    if (!names && known) {
        uint32_t name = p.tokens.identifier(p.position + i);
        NameKind kind{};
        if (qualified)
            /* [temp.spec.partial.match]: the arguments may select a
               partial or explicit specialization, whose member templates
               the primary template need not declare */
            kind = p.lookup_qualified_or_specialization(scope, name);
        else
            kind = p.names.lookup_unqualified(name);
        names = p.names_template(kind, qualified, false) &&
                kind != NameKind::Function && kind != NameKind::NotDeclared;
        found = kind != NameKind::NotDeclared;
    }
    /* [temp.names]/2: a name is a template-name when lookup finds a
       template.  The parser cannot look into this type (an alias of a
       specialization), which is not dependent, so no template is written
       before the name: it may be a template's when some class declares a
       member template of it, as member_name_may_be_template says, and the
       '::' after the '>' says it is a component.  So may one be that the
       parser finds in no class it knows: a member of a base it cannot look
       into, and a first component that it finds nowhere: a member of the
       class it cannot look into whose member function this is */
    if (!names && !found && !p.qualifier_dependent)
        names = p.names.declared_as_member_template(
            p.tokens.identifier(p.position + i));
    if (!names)
        return 0;
    unsigned end = p.angle_group_end(i + 1);
    if (!end || !p.at(PreprocessingOpOrPunc::ColonColon, end))
        return 0;
    *arguments = true;
    return end;
}

bool Parser::ends_expression_at(unsigned ahead)
{
    return at(PreprocessingOpOrPunc::Comma, ahead) ||
           at(PreprocessingOpOrPunc::RightParenthesis, ahead) ||
           at(PreprocessingOpOrPunc::RightBracket, ahead) ||
           at(PreprocessingOpOrPunc::RightBrace, ahead) ||
           at(PreprocessingOpOrPunc::Semicolon, ahead);
}

/* Whether the tokens from the '<' at the current one, after a name that may
   be a template's or a data member's, are better read as comparisons.  What
   follows the '>' can begin an operand of it, and an operator that binds
   weaker than '<' ([expr.rel]) divides the group: m<a || b> -c is
   (m < a) || (b > -c).  Undivided, m<a> -c is the chain (m < a) > -c, which
   no one writes and clang refuses. */
bool Parser::angle_group_compares()
{
    unsigned end = angle_group_end(0);
    if (!end || type_argument_follows())
        return false;
    if (at(PreprocessingOpOrPunc::Exclamation, end) ||
        at(PreprocessingOpOrPunc::Tilde, end))
        return true;
    if (!at(PreprocessingOpOrPunc::Plus, end) &&
        !at(PreprocessingOpOrPunc::Minus, end) &&
        !at(PreprocessingOpOrPunc::Star, end) &&
        !at(PreprocessingOpOrPunc::Ampersand, end) &&
        !at(PreprocessingOpOrPunc::PlusPlus, end) &&
        !at(PreprocessingOpOrPunc::MinusMinus, end) &&
        !at(PreprocessingOpOrPunc::LeftBracket, end))
        return false;
    for (unsigned i = 1; i + 1 < end; i++) {
        unsigned nested = group_end(i);
        if (at(PreprocessingOpOrPunc::Less, i) && !less_than_operator(i))
            nested = angle_group_end(i);
        if (nested > i) {
            i = nested - 1;
            continue;
        }
        /* (the declarator of a type: const T &> or T &&,) */
        bool declarator = i + 2 == end ||
                          at(PreprocessingOpOrPunc::Comma, i + 1) ||
                          at(PreprocessingOpOrPunc::Ellipsis, i + 1);
        if (at(PreprocessingOpOrPunc::Comma, i) ||
            at(PreprocessingOpOrPunc::BarBar, i) ||
            at(PreprocessingOpOrPunc::EqualEqual, i) ||
            at(PreprocessingOpOrPunc::ExclamationEqual, i) ||
            at(PreprocessingOpOrPunc::Bar, i) ||
            at(PreprocessingOpOrPunc::Caret, i) ||
            at(PreprocessingOpOrPunc::Question, i) ||
            (!declarator && (at(PreprocessingOpOrPunc::AmpersandAmpersand, i) ||
                             at(PreprocessingOpOrPunc::Ampersand, i))))
            return true;
    }
    return false;
}

/* whether token a, of the template-id a specialization was defined with, and
   token b, of one written here, are the same: the parameters of the
   template-heads around each by their positions ([temp.over.link]/6) */
bool Parser::same_template_id_token(const SpecializationRegion &r, TokenIndex a,
                                    TokenIndex b)
{
    if (tokens[a].kind == TokenKind::Identifier &&
        tokens[b].kind == TokenKind::Identifier) {
        const auto mine = names.template_parameter(
            names.enclosing_region(r.region), tokens.identifier(a));
        const auto theirs =
            names.template_parameter(names.current(), tokens.identifier(b));
        if (mine && theirs && mine->head == theirs->head)
            return mine->index == theirs->index;
    }
    OwnedBuffer x, y;
    tokens.spelling(a, x.get());
    tokens.spelling(b, y.get());
    return x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

/* whether the template-id at b is the one specialization r was defined with */
bool Parser::same_template_id(const SpecializationRegion &r, TokenIndex b,
                              TokenIndex end)
{
    const uint32_t length = r.end - r.first;
    if (b + length > end)
        return false;
    for (uint32_t i = 0; i < length; i++)
        if (!same_template_id_token(r, r.first + i, b + i))
            return false;
    return true;
}

/*
 * whether r's template-id and the one at b (of length_b tokens) are
 * the same but for their nested-name-specifiers: GraphTraits<ExplodedGraph *>
 * written under using-directives for GraphTraits<clang::ento::ExplodedGraph
 * *>.  The parser cannot resolve the names; a caller takes only a unique
 * match.
 */
bool Parser::same_unqualified_template_id(const SpecializationRegion &r,
                                          TokenIndex b, uint32_t length_b,
                                          TokenIndex end)
{
    const TokenIndex a = r.first;
    const uint32_t length_a = r.end - r.first;
    if (b + length_b > end)
        return false;
    uint32_t i = 0, k = 0;
    for (;;) {
        while (
            i < length_a &&
            ((tokens[a + i].kind == TokenKind::Identifier && i + 1 < length_a &&
              is_operator(tokens[a + i + 1],
                          PreprocessingOpOrPunc::ColonColon)) ||
             is_operator(tokens[a + i], PreprocessingOpOrPunc::ColonColon)))
            i++;
        while (
            k < length_b &&
            ((tokens[b + k].kind == TokenKind::Identifier && k + 1 < length_b &&
              is_operator(tokens[b + k + 1],
                          PreprocessingOpOrPunc::ColonColon)) ||
             is_operator(tokens[b + k], PreprocessingOpOrPunc::ColonColon)))
            k++;
        if (i == length_a || k == length_b)
            return i == length_a && k == length_b;
        if (!same_template_id_token(r, a + i, b + k))
            return false;
        i++;
        k++;
    }
}

/* [temp.expl.spec]/7: the region of the explicit specialization of class
   template `primary` that the template-id from `id_first` up to `end` names,
   the template's own when none does */
ScopeIndex Parser::specialization_region(ScopeIndex primary,
                                         TokenIndex id_first, TokenIndex end)
{
    /* (the same arguments with other qualifiers: one such specialization
       only) */
    ScopeIndex loose = primary;
    uint32_t loose_count = 0;
    for (size_t i = specialization_regions.size(); i-- > 0;) {
        const SpecializationRegion &r = specialization_regions[i];
        if (r.primary != primary)
            continue;
        if (same_template_id(r, id_first, end))
            return r.region;
        if (same_unqualified_template_id(r, id_first, end - id_first, end)) {
            loose = r.region;
            loose_count++;
        }
    }
    if (loose_count == 1)
        return loose;
    return primary;
}

NodeIndex Parser::nested_name_specifier(ScopeIndex *scope, bool *known,
                                        bool template_ids, bool member)
{
    (void)template_ids;
    size_t mark = begin_node();
    TokenIndex first = position;
    bool qualified = false;
    *known = true;
    *scope = names.current();
    qualifier_dependent = false;
    last_qualifier_name = 0;
    bool global_namespace = false;
    if (at(PreprocessingOpOrPunc::ColonColon)) {
        add_token();
        *scope = DeclaredNames::global_namespace;
        qualified = true;
    } else if (at(StandardKeyword::Decltype)) {
        uint64_t before = names.dependent_found;
        decltype_specifier();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::ColonColon))
            return expected("'::' after the decltype-specifier",
                            "expr.prim.id.qual");
        *known = false;
        qualifier_dependent = names.dependent_found != before;
        qualified = true;
    }
    for (;;) {
        /* pack-index-specifier :: (P2662R3, C++26): a later edition's */
        if (at_identifier() && at(PreprocessingOpOrPunc::Ellipsis, 1) &&
            at(PreprocessingOpOrPunc::LeftBracket, 2))
            return beyond_this_step();
        bool arguments = false, template_keyword = false;
        unsigned length = nested_component_length(
            *this, qualified, *known, *scope, &arguments, &template_keyword);
        if (!length)
            break;
        if (template_keyword)
            add_token();
        uint32_t name = tokens.identifier(position);
        ScopeIndex found = 0;
        NameKind kind = NameKind::NotDeclared;
        bool found_dependent = false;
        if (*known) {
            if (qualified) {
                found_dependent = qualifier_dependent;
                kind = names.lookup_qualified_nested(*scope, name, found,
                                                     found_dependent);
            } else
                kind = names.lookup_unqualified_nested(name, found,
                                                       found_dependent);
        }
        bool in_class =
            qualified && *known && names.kind_of(*scope) == ScopeKind::Class;
        size_t id_mark = begin_node();
        TokenIndex id_first = position;
        add_token();
        bool arguments_dependent = false;
        if (arguments) {
            uint64_t before = names.dependent_found;
            /* (the arguments have qualifiers of their own) */
            const bool depends = qualifier_dependent;
            template_id_rest(id_mark, id_first, SyntaxKind::SimpleTemplateId);
            if (failed())
                return 0;
            qualifier_dependent = depends;
            arguments_dependent = names.dependent_found != before;
        }
        /* [temp.local]/1: with arguments, the injected-class-name of a
           specialization is its template's name */
        for (size_t i = specialization_regions.size(); arguments && i-- > 0;)
            if (specialization_regions[i].region == found) {
                found = specialization_regions[i].primary;
                break;
            }
        if (!*known) {
            /* [temp.res]/4: a name after a dependent nested-name-specifier
               "is implicitly assumed to name a type"; after another type
               the parser cannot look into it is unknown */
        } else if (kind == NameKind::NamespaceName && !arguments) {
            if (!qualified && !found_dependent) {
                ScopeIndex outermost = 0;
                bool outermost_dependent = false;
                /* (one a using-directive makes visible there may be a
                   nearer scope's own too, or one of several) */
                global_namespace =
                    names.global_itself_declares(name) &&
                    names.lookup_qualified_nested(
                        DeclaredNames::global_namespace, name, outermost,
                        outermost_dependent) == NameKind::NamespaceName &&
                    outermost == found;
            }
            *scope = found;
        } else if (kind == NameKind::TemplateName && arguments && found &&
                   names.kind_of(found) == ScopeKind::Class) {
            /* a specialization of a class template: its members are looked
               up in the primary template, whose members the parser knows
               (the current instantiation, [temp.dep.type]/1, in an
               out-of-class member's declarator-id); one that depends on a
               template parameter is dependent outside the template */
            *scope = found;
            if (arguments_dependent && !names.encloses_current(found))
                qualifier_dependent = true;
            /* [temp.expl.spec]/7: an explicit specialization has its own
               members: those of the one these arguments name */
            *scope = specialization_region(found, id_first, position);
        } else if ((kind == NameKind::TypeName ||
                    kind == NameKind::TemplateName) &&
                   found && names.kind_of(found) == ScopeKind::Class &&
                   (!found_dependent || names.encloses_current(found))) {
            /* a class whose members the parser knows, or a class template's
               injected-class-name ([temp.local]/1) */
            *scope = found;
        } else if (kind == NameKind::TypeName ||
                   kind == NameKind::TemplateName) {
            *known = false; /* an enumeration, a typedef-name, a
                               specialization */
            if (found_dependent || arguments_dependent)
                qualifier_dependent = true;
        } else if ((kind == NameKind::NotDeclared && (in_class || member)) ||
                   template_keyword) {
            /* a member or base class the parser does not know */
            *known = false;
        } else if (arguments) {
            /* (of a function, variable or concept template, which the
               lookup of a name before :: does not find: whatever the rest
               is, analysis says that it is no class) */
            *known = false;
        } else if (!qualified && kind == NameKind::NotDeclared &&
                   names_dependent_base_member(name)) {
            *known = false;
            qualifier_dependent = true;
        } else {
            /* [basic.lookup.qual]/1: "If the name found does not
               designate a namespace or a class, enumeration, or dependent
               type, the program is ill-formed": a semantic rule; a name
               declared where the parser cannot see it is the same to it */
            /* (a first name no declaration has, std:: without <...>, is
               an error whatever the rest is: [impl.clang] "use of
               undeclared identifier") */
            if (!qualified && kind == NameKind::NotDeclared && !arguments &&
                undeclared_for_certain(name, true))
                return violates_whatever_the_names(
                    "a nested-name-specifier's first name that lookup finds",
                    "basic.lookup.qual", id_first);
            return beyond_this_step();
        }
        last_qualifier_name = name;
        add_token(); /* :: */
        qualified = true;
    }
    if (position == first)
        return 0;
    if (qualifier_dependent)
        names.dependent_found++;
    return finish_node(
        SyntaxKind::NestedNameSpecifier, mark, first,
        SyntaxFacts().with(SyntaxFact::GlobalNamespace, global_namespace));
}

/*
 * [basic.lookup.classref]/1: after . or -> a name followed by < is looked up
 * "in the class of the object expression" to tell whether the < begins a
 * template-argument-list or is the less-than operator; "If the identifier
 * is not found, it is then looked up in the context of the entire
 * postfix-expression and shall name a class template".  The parser has no
 * types, so the class of the object expression is every class it has read:
 * the name can be a member template only if some class declares one of
 * that name, or if the context finds a class template (a function template
 * found in the context is not a template name here, as in clang:
 * `s.ft<int>(1)` is a less-than).  A name no class declares as a template
 * is not one in any class, so `l->offset < a || l->offset > (b)` is two
 * less-than and greater-than operators.  After a nested-name-specifier of
 * a known class the name is looked up in that class
 * ([basic.lookup.qual]), whose members the parser knows; a qualifier it
 * does not know leaves the name possible.
 */
bool Parser::member_name_may_be_template(uint32_t name, bool qualified,
                                         bool known, ScopeIndex scope)
{
    if (qualified) {
        if (!known)
            return true;
        NameKind found = names.lookup_qualified(scope, name);
        if (found == NameKind::NotDeclared)
            return true;
        return is_template_kind(found);
    }
    if (names.declared_as_member_template(name))
        return true;
    return names.lookup_unqualified(name) == NameKind::TemplateName;
}

/*
 * The id-expression of an expression ([expr.prim.id]/1):
 *
 *     id-expression:
 *         unqualified-id
 *         qualified-id
 *
 *     unqualified-id:
 *         identifier
 *         operator-function-id
 *         conversion-function-id
 *         literal-operator-id
 *         ~ type-name
 *         ~ decltype-specifier
 *         template-id
 *
 *     qualified-id:
 *         nested-name-specifier template_opt unqualified-id
 *
 * An identifier passes through; ~ type-name is an unqualified-id node, and
 * only after a nested-name-specifier or, with member, after . or ->
 * ([expr.unary.op]/10: "a ~ followed by a type-name or decltype-specifier
 * in a member access expression or qualified-id is unambiguously parsed as
 * a destructor name").  The operator names are operator-function.cpp's;
 * template and template-ids are P7's.
 *
 * [expr.prim.id.unqual]/1: "An identifier is only an id-expression if it
 * has been suitably declared", which is the semantic analysis's to check.
 * What the grammar needs is whether a '<' after the name begins a
 * template-argument-list ([temp.names]/3: "When a name is considered to be
 * a template-name, and it is followed by a <, the < is always taken as the
 * delimiter of a template-argument-list and never as the less-than
 * operator"): it does not after a name declared as a variable, function or
 * enumerator, and after any other name the tokens are P7's to read.  A
 * member's name ([basic.lookup.classref]/1: "The identifier is first looked
 * up in the class of the object expression") and a name of a class's scope
 * are unknown here, a member of the object's class until types are known
 * (the class of the object expression is the semantic analysis's).
 */
NodeIndex Parser::id_expression(bool member)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    ScopeIndex scope = 0;
    bool known = true;
    NodeIndex qualifier = 0;
    unsigned end = 0;
    if (member && at(StandardKeyword::Template) && at_identifier(1) &&
        at(PreprocessingOpOrPunc::Less, 2) && (end = angle_group_end(2)) &&
        at(PreprocessingOpOrPunc::ColonColon, end)) {
        /* . template simple-template-id :: unqualified-id: a member of a
           class template's specialization named in the object's class */
        size_t qualifier_mark = begin_node();
        TokenIndex qualifier_first = position;
        add_token();
        size_t id_mark = begin_node();
        TokenIndex id_first = position;
        add_token();
        template_id_rest(id_mark, id_first, SyntaxKind::SimpleTemplateId);
        if (failed())
            return 0;
        add_token(); /* :: */
        /* the components after it (w.template W<int>::W::n), in the
           specialization the parser does not look into: a name and ::,
           or template, a simple-template-id and :: ([temp.names]/4: a <
           after such a name without template is an operator) */
        for (;;) {
            unsigned name_at = 0;
            if (at(StandardKeyword::Template))
                name_at = 1;
            if (!at_identifier(name_at))
                break;
            if (!name_at && at(PreprocessingOpOrPunc::ColonColon, 1)) {
                add_token();
                add_token();
                continue;
            }
            unsigned close = 0;
            if (!name_at || !at(PreprocessingOpOrPunc::Less, 2) ||
                !(close = angle_group_end(2)) ||
                !at(PreprocessingOpOrPunc::ColonColon, close))
                break;
            add_token(); /* template */
            size_t component_mark = begin_node();
            TokenIndex component_first = position;
            add_token();
            template_id_rest(component_mark, component_first,
                             SyntaxKind::SimpleTemplateId);
            if (failed())
                return {};
            add_token(); /* :: */
        }
        qualifier = finish_node(SyntaxKind::NestedNameSpecifier, qualifier_mark,
                                qualifier_first);
        known = false;
        qualifier_dependent = false;
    } else if (nested_name_specifier_follows(0) ||
               at(StandardKeyword::Decltype)) {
        qualifier = nested_name_specifier(&scope, &known, false, member);
        if (failed())
            return 0;
    }
    /* [temp.names]/4: "A < is interpreted as the delimiter of a
       template-argument-list if it follows a name that is not a
       conversion-function-id and ... that is preceded by the keyword
       template" */
    bool template_keyword = false;
    if (at(StandardKeyword::Template)) {
        if (!qualifier && !member)
            return expected("an id-expression", "expr.prim.id");
        add_token();
        template_keyword = true;
        /* [expr.prim.id.dtor]: p->template ~T() is parsed as the destructor
           name; sema diagnoses the keyword ([impl.clang]) */
        if (!at_identifier() && !at(StandardKeyword::Operator) &&
            !(member && at(PreprocessingOpOrPunc::Tilde)))
            return expected("a template-id after template", "temp.names");
    }
    bool dependent_qualifier = qualifier && qualifier_dependent;
    if (at(StandardKeyword::Operator)) {
        operator_unqualified_id(template_keyword);
        if (failed())
            return 0;
    } else if (at(PreprocessingOpOrPunc::Tilde) && (qualifier || member)) {
        size_t tilde_mark = begin_node();
        TokenIndex tilde_first = position;
        add_token();
        if (at(StandardKeyword::Decltype)) {
            decltype_specifier();
            if (failed())
                return 0;
        } else if (at_identifier()) {
            size_t id_mark = begin_node();
            TokenIndex id_first = position;
            add_token();
            if (at(PreprocessingOpOrPunc::Less)) {
                /* ~ simple-template-id names the destructor of a
                   specialization ([class.dtor]/1) */
                template_id_rest(id_mark, id_first,
                                 SyntaxKind::SimpleTemplateId);
                if (failed())
                    return 0;
            }
        } else {
            return expected("a type-name or decltype-specifier after '~'",
                            "expr.prim.id.unqual");
        }
        finish_node(SyntaxKind::UnqualifiedId, tilde_mark, tilde_first);
    } else if (at_identifier()) {
        uint32_t name = tokens.identifier(position);
        NameKind kind = NameKind::NotDeclared;
        if (!member && known) {
            if (qualifier)
                kind = names.lookup_qualified(scope, name);
            else
                kind = names.lookup_unqualified(name);
        }
        /* (a class with a base the parser cannot look into is as one it does
           not know, for a name it does not declare) */
        bool may_have =
            !known || (qualifier && !member && kind == NameKind::NotDeclared &&
                       names.may_have_unknown_members(scope));
        size_t id_mark = begin_node();
        TokenIndex id_first = position;
        add_token();
        /* [temp.names]/5: "A name prefixed by the keyword template shall be
           a template-id or the name shall refer to a class template or an
           alias template": after . or -> it names a member, never a class
           template in an expression */
        if (template_keyword && member && !qualifier &&
            !at(PreprocessingOpOrPunc::Less)) {
            /* (whatever it names, unless :: follows: a class template's
               name before :: may be one, [temp.names]/5's second case) */
            if (!at(PreprocessingOpOrPunc::ColonColon))
                return violates_whatever_the_names(
                    "a template-argument-list after a member name prefixed "
                    "by template",
                    "temp.names", position);
            return expected("a template-argument-list after a member name "
                            "prefixed by template",
                            "temp.names");
        }
        if (at(PreprocessingOpOrPunc::Less)) {
            /* [temp.names]/4: (a dependent name's < is an operator without
               the keyword, which analysis asks for before a type) */
            if (template_keyword ||
                (known && !member && is_template_kind(kind)) ||
                ((dependent_qualifier || (member && !qualifier)) &&
                 type_argument_follows())) {
                template_id_rest(id_mark, id_first,
                                 SyntaxKind::SimpleTemplateId);
                if (failed())
                    return 0;
            } else if (known && !member && !qualifier &&
                       (names_template(kind, false, false) ||
                        (kind == NameKind::NotDeclared &&
                         undeclared_before_less(name) &&
                         angle_group_follows_call_with_arguments()))) {
                /* ([impl.clang] before C++20 a name that lookup found
                   nothing for is one only where a call with arguments
                   follows, which argument-dependent lookup searches: as
                   clang's extension) */
                /* [temp.names]/2: "A name is also considered to refer to a
                   template if it is an unqualified-id followed by a < and
                   name lookup either finds one or more functions or finds
                   nothing" (P0846R0, C++20) */
                template_id_rest(id_mark, id_first,
                                 SyntaxKind::SimpleTemplateId);
                if (failed())
                    return 0;
            } else if ((member || !known ||
                        (qualifier && kind == NameKind::NotDeclared)) &&
                       !dependent_qualifier &&
                       (!member || member_name_may_be_template(
                                       name, qualifier != 0, known, scope))) {
                /* (of a type the parser does not know, a decltype's, too:
                   decltype(x)::v<int> && y) */
                bool maybe_var =
                    (member || (qualifier && may_have)) &&
                    names.declared_as_member_variable_template(name) &&
                    (member || !angle_group_compares());
                /* [temp.names]/3: a member function template named without
                   a call (g.f<3>, as an argument or an initializer) is
                   followed by a token that ends the expression, which no
                   comparison a < b > ... can be */
                bool ends_expression = false;
                /* (nor of a type the parser does not know, a decltype's:
                   decltype(x)::m<3>, or one whose partial specialization
                   declares it: Bind<decltype(&S::f)>::call<&S::f>) */
                if (!member ||
                    (!maybe_var && names.declared_as_member_template(name))) {
                    unsigned after = angle_group_end(0);
                    ends_expression = after && ends_expression_at(after);
                }
                if (angle_group_follows_call() ||
                    (maybe_var && angle_group_end(0)) || ends_expression) {
                    /* a member's name, a name of a class the parser does not
                       know and one a known class does not declare (a partial
                       specialization may) may be a template's: the tokens are a template-id
                       when they parse as one and a call, a '::', or (for a
                       member variable template) an operator/punctuator follows.
                       The token scan first: a speculative parse per '<' of
                       r.a < r.b && r.a < r.b && ... is exponential */
                    bool template_id = false;
                    {
                        TentativeParse attempt(*this);
                        template_id_rest(id_mark, id_first,
                                         SyntaxKind::SimpleTemplateId);
                        if (!failed() &&
                            (at(PreprocessingOpOrPunc::LeftParenthesis) ||
                             at(PreprocessingOpOrPunc::ColonColon) ||
                             (maybe_var &&
                              peek().kind == TokenKind::OperatorOrPunctuator) ||
                             (ends_expression && ends_expression_at(0)))) {
                            attempt.commit();
                            template_id = true;
                        }
                    }
                    /* (its node took the name's place) */
                    if (!template_id) {
                        pending.resize(id_mark);
                        pending.append(SyntaxChild::token(id_first));
                    }
                }
            }
        }
    } else if (template_keyword) {
        return expected("a template-id after template", "temp.names");
    } else if (qualifier) {
        return expected("an unqualified-id after the nested-name-specifier",
                        "expr.prim.id.qual");
    } else {
        return expected("an id-expression", "expr.prim.id");
    }
    if (!qualifier)
        return 0; /* an unqualified-id passes through */
    return finish_node(SyntaxKind::QualifiedId, mark, first);
}

/*
 * [dcl.decl]/4:
 *
 *     declarator-id:
 *         ..._opt id-expression
 *
 * [expr.prim.id.unqual]:
 *
 *     unqualified-id:
 *         identifier
 *         operator-function-id
 *         conversion-function-id
 *         literal-operator-id
 *         ~ type-name
 *         ~ decltype-specifier
 *         template-id
 *
 * [expr.prim.id.qual]:
 *
 *     qualified-id:
 *         nested-name-specifier template_opt unqualified-id
 *
 * template-ids and the ... of a pack are P7's.  An identifier passes
 * through; ~ type-name is an unqualified-id node, the operator names are
 * their own (operator-function.cpp).  A declarator-id that names a member of a
 * class the parser knows makes the names after it be looked up in the
 * class ([basic.scope.class]/1: "The potential scope of a declaration that
 * extends to or past the end of a class definition also extends to the
 * regions defined by its member definitions, even if the members are
 * defined lexically outside the class").
 */
NodeIndex Parser::declarator_id(DeclaratorFacts &facts)
{
    /* [dcl.decl]/4: declarator-id: ..._opt id-expression, a function
       parameter pack ([temp.variadic]/3) */
    if (at(PreprocessingOpOrPunc::Ellipsis)) {
        add_token();
        facts.pack = true;
    }
    size_t mark = begin_node();
    TokenIndex first = position;
    /* [stmt.ambig]: T(f<0>()); declares nothing, no template being
       specialized in a block ([temp.expl.spec]/2): an expression */
    if (block_scope && facts.parenthesized && at_identifier() &&
        at(PreprocessingOpOrPunc::Less, 1) && !explicit_declaration)
        if (unsigned end = angle_group_end(1);
            end && !at(PreprocessingOpOrPunc::ColonColon, end))
            return expected("a declarator-id that is no template-id",
                            "dcl.meaning");
    ScopeIndex scope = 0;
    bool known = false;
    /* [class.qual]/2: C::C, with no type before it */
    unsigned length = 0;
    const bool names_class =
        facts.typeless && classify_name(0, &length) == NameClass::Constructor;
    NodeIndex qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    facts.has_id = true;
    facts.id_first = position;
    /* ... and one that names a member of a namespace in the namespace
       ([basic.lookup.qual]/3: "names following the qualified-id are looked
       up in the scope of the member's class or namespace"), when the
       declaration is in a namespace (which encloses the member's,
       [namespace.memdef]/2); a friend declaration in a class still finds
       the class's names */
    if (qualifier && known &&
        (names.kind_of(scope) == ScopeKind::Class ||
         (names.kind_of(scope) == ScopeKind::Namespace &&
          (names.kind_of(names.current()) == ScopeKind::Namespace ||
           (names.kind_of(names.current()) == ScopeKind::TemplateParameter &&
            names.kind_of(names.nearest_namespace_or_block()) ==
                ScopeKind::Namespace))))) {
        facts.has_member_of = true;
        facts.member_of = scope;
    }
    bool dependent_qualifier = qualifier && qualifier_dependent;
    bool template_keyword = qualifier && accept(StandardKeyword::Template);
    NodeIndex unqualified = 0;
    size_t id_mark = begin_node();
    if (at(StandardKeyword::Operator)) {
        unqualified = operator_unqualified_id(template_keyword);
        if (failed())
            return 0;
    } else if (at(PreprocessingOpOrPunc::Tilde)) {
        /* ~ type-name: a destructor ([class.dtor]) */
        size_t tilde_mark = begin_node();
        add_token();
        if (at(StandardKeyword::Decltype))
            return beyond_this_step();
        if (!at_identifier())
            return expected("a type-name after '~'", "expr.prim.id.unqual");
        size_t name_mark = begin_node();
        TokenIndex name_first = position;
        add_token();
        /* ~ simple-template-id: the class-name of [class.dtor]/1 that
           names a specialization (~A<T>) */
        if (at(PreprocessingOpOrPunc::Less)) {
            template_id_rest(name_mark, name_first,
                             SyntaxKind::SimpleTemplateId);
            if (failed())
                return {};
        }
        unqualified =
            finish_node(SyntaxKind::UnqualifiedId, tilde_mark, facts.id_first);
    } else if (at_identifier()) {
        if (!qualifier)
            facts.name = tokens.identifier(position);
        /* [class.ctor]/1: ... or in the class, the injected-class-name */
        const uint32_t name = tokens.identifier(position);
        facts.constructor =
            names_class ||
            (facts.typeless && !qualifier && name == member_class_name) ||
            /* (in parentheses, (C::C)(int)) */
            (facts.typeless && facts.has_member_of &&
             names.kind_of(scope) == ScopeKind::Class &&
             names.injected_class_name(scope, name));
        add_token();
    } else {
        return expected("an identifier", "expr.prim.id.unqual");
    }
    (void)unqualified;
    /* [temp.names]/4: a name of the current instantiation (E<T>::e<U*> in
       the declarator of E<T>'s member) is not "template" dependent: its
       class is known */
    /* (whatever the names are when the nested-name-specifier is a
       template parameter's T::, which never nominates a class whose member
       a declarator may declare, [dcl.meaning]/1; A<T>:: may be the
       current instantiation) */
    if (at(PreprocessingOpOrPunc::Less) && dependent_qualifier &&
        !template_keyword && !facts.has_member_of && !type_argument_follows())
        return violates("template before a dependent template-name",
                        "temp.names", position - 1);
    if (at(PreprocessingOpOrPunc::Less)) {
        /* a template-id: an explicit specialization's or a partial
           specialization's name ([temp.expl.spec], [temp.spec.partial]),
           which declares no new name */
        SyntaxKind kind = SyntaxKind::TemplateId;
        if (tokens[facts.id_first].kind == TokenKind::Identifier &&
            unqualified == 0)
            kind = SyntaxKind::SimpleTemplateId;
        template_id_rest(id_mark, facts.id_first, kind);
        if (failed())
            return 0;
        facts.template_id = true;
        /* [impl.clang]: S<T>(...) in the definition of S declares a
           constructor, as before C++20 */
        facts.constructor = facts.constructor && !names_class && !qualifier &&
                            !facts.has_member_of;
        facts.name = 0;
    }
    facts.id_last = position - 1;
    if (!qualifier)
        return 0; /* an unqualified-id passes through */
    facts.qualified_id = true;
    return finish_node(SyntaxKind::QualifiedId, mark, first);
}

} // namespace cplusplus

} // extern "C++"
