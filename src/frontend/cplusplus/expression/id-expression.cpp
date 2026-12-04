/*
 * id-expression.cpp: [expr.prim.id] Names: the id-expression of an
 * expression, the declarator-id of [dcl.decl] and the
 * nested-name-specifier of [expr.prim.id.qual].
 *
 *     id-expression:
 *         unqualified-id
 *         qualified-id
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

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
bool parser::nested_name_specifier_follows(unsigned ahead)
{
    if (at(preprocessing_op_or_punc::COLON_COLON, ahead))
        return true;
    if (!at_identifier(ahead))
        return false;
    if (at(preprocessing_op_or_punc::COLON_COLON, ahead + 1))
        return true;
    if (!at(preprocessing_op_or_punc::LESS, ahead + 1))
        return false;
    name_kind kind =
        names.lookup_unqualified(tokens.identifier(position + ahead));
    if (!is_template_kind(kind))
        return false;
    unsigned end = angle_group_end(ahead + 1);
    return end && at(preprocessing_op_or_punc::COLON_COLON, end);
}

/*
 * One component of a nested-name-specifier at the current token, before
 * its '::': template_opt identifier or template_opt simple-template-id.
 * Its length in tokens, or 0 when it is none.  A '<' after the name begins
 * a template-argument-list when [temp.names]/2-4 say so (names_template;
 * after a dependent specifier only after template).
 */
static unsigned nested_component_length(parser &p, bool qualified, bool known,
                                        scope_index scope, bool *arguments,
                                        bool *template_keyword)
{
    unsigned i = 0;
    *template_keyword = false;
    *arguments = false;
    if (qualified && p.at(standard_keyword::template_)) {
        *template_keyword = true;
        i = 1;
    }
    if (!p.at_identifier(i))
        return 0;
    if (p.at(preprocessing_op_or_punc::COLON_COLON, i + 1))
        return i + 1;
    if (!p.at(preprocessing_op_or_punc::LESS, i + 1))
        return 0;
    bool names = *template_keyword;
    if (!names && known) {
        uint32_t name = p.tokens.identifier(p.position + i);
        name_kind kind;
        if (qualified)
            /* [temp.spec.partial.match]: the arguments may select a
               partial or explicit specialization, whose member templates
               the primary template need not declare */
            kind = p.lookup_qualified_or_specialization(scope, name);
        else
            kind = p.names.lookup_unqualified(name);
        names = p.names_template(kind, qualified, false) &&
                kind != name_kind::function && kind != name_kind::not_declared;
    }
    /* [temp.names]/2: a name is a template-name when lookup finds a
       template.  The parser cannot look into this type (an alias of a
       specialization), which is not dependent, so no template is written
       before the name: it may be a template's when some class declares a
       member template of it, as member_name_may_be_template says, and the
       '::' after the '>' says it is a component */
    if (!names && qualified && !known && !p.qualifier_dependent)
        names = p.names.declared_as_member_template(
            p.tokens.identifier(p.position + i));
    if (!names)
        return 0;
    unsigned end = p.angle_group_end(i + 1);
    if (!end || !p.at(preprocessing_op_or_punc::COLON_COLON, end))
        return 0;
    *arguments = true;
    return end;
}

bool parser::ends_expression_at(unsigned ahead)
{
    return at(preprocessing_op_or_punc::COMMA, ahead) ||
           at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, ahead) ||
           at(preprocessing_op_or_punc::RIGHT_BRACKET, ahead) ||
           at(preprocessing_op_or_punc::RIGHT_BRACE, ahead) ||
           at(preprocessing_op_or_punc::SEMICOLON, ahead);
}

bool parser::same_template_id(token_index a, token_index b, uint32_t length)
{
    if (b + length > position)
        return false;
    for (uint32_t i = 0; i < length; i++) {
        owned_buffer x, y;
        tokens.spelling(a + i, x.get());
        tokens.spelling(b + i, y.get());
        if (x.size() != y.size() || memcmp(x.data(), y.data(), x.size()))
            return false;
    }
    return true;
}

node_index parser::nested_name_specifier(scope_index *scope, bool *known,
                                         bool template_ids, bool member)
{
    (void)template_ids;
    size_t mark = begin_node();
    token_index first = position;
    bool qualified = false;
    *known = true;
    *scope = names.current();
    qualifier_dependent = false;
    last_qualifier_name = 0;
    if (at(preprocessing_op_or_punc::COLON_COLON)) {
        add_token();
        *scope = declared_names::global_namespace;
        qualified = true;
    } else if (at(standard_keyword::decltype_)) {
        uint64_t before = names.dependent_found;
        decltype_specifier();
        if (failed())
            return 0;
        if (!accept(preprocessing_op_or_punc::COLON_COLON))
            return expected("'::' after the decltype-specifier",
                            "expr.prim.id.qual");
        *known = false;
        qualifier_dependent = names.dependent_found != before;
        qualified = true;
    }
    for (;;) {
        /* pack-index-specifier :: (P2662R3, C++26): a later edition's */
        if (at_identifier() && at(preprocessing_op_or_punc::ELLIPSIS, 1) &&
            at(preprocessing_op_or_punc::LEFT_BRACKET, 2))
            return beyond_this_step();
        bool arguments = false, template_keyword = false;
        unsigned length = nested_component_length(
            *this, qualified, *known, *scope, &arguments, &template_keyword);
        if (!length)
            break;
        if (template_keyword)
            add_token();
        uint32_t name = tokens.identifier(position);
        scope_index found = 0;
        name_kind kind = name_kind::not_declared;
        bool found_dependent = false;
        if (*known) {
            if (qualified)
                kind = names.lookup_qualified_nested(*scope, name, found,
                                                     found_dependent);
            else
                kind = names.lookup_unqualified_nested(name, found,
                                                       found_dependent);
        }
        bool in_class =
            qualified && *known && names.kind_of(*scope) == scope_kind::class_;
        size_t id_mark = begin_node();
        token_index id_first = position;
        add_token();
        bool arguments_dependent = false;
        if (arguments) {
            uint64_t before = names.dependent_found;
            template_id_rest(id_mark, id_first,
                             syntax_kind::simple_template_id);
            if (failed())
                return 0;
            arguments_dependent = names.dependent_found != before;
        }
        if (!*known) {
            /* [temp.res]/4: a name after a dependent nested-name-specifier
               "is implicitly assumed to name a type"; after another type
               the parser cannot look into it is unknown */
        } else if (kind == name_kind::namespace_name && !arguments) {
            *scope = found;
        } else if (kind == name_kind::template_name && arguments && found &&
                   names.kind_of(found) == scope_kind::class_) {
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
            for (size_t i = specialization_regions.size(); i-- > 0;) {
                const specialization_region &r = specialization_regions[i];
                if (r.primary == found &&
                    same_template_id(r.first, id_first, r.end - r.first)) {
                    *scope = r.region;
                    break;
                }
            }
        } else if ((kind == name_kind::type_name ||
                    kind == name_kind::template_name) &&
                   found && names.kind_of(found) == scope_kind::class_ &&
                   (!found_dependent || names.encloses_current(found))) {
            /* a class whose members the parser knows, or a class template's
               injected-class-name ([temp.local]/1) */
            *scope = found;
        } else if (kind == name_kind::type_name ||
                   kind == name_kind::template_name) {
            *known = false; /* an enumeration, a typedef-name, a
                               specialization */
            if (found_dependent || arguments_dependent)
                qualifier_dependent = true;
        } else if ((kind == name_kind::not_declared && (in_class || member)) ||
                   template_keyword) {
            /* a member or base class the parser does not know */
            *known = false;
        } else {
            /* [basic.lookup.qual]/1: "If the name found does not
               designate a namespace or a class, enumeration, or dependent
               type, the program is ill-formed": a semantic rule; a name
               declared where the parser cannot see it is the same to it */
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
    return finish_node(syntax_kind::nested_name_specifier, mark, first);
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
bool parser::member_name_may_be_template(uint32_t name, bool qualified,
                                         bool known, scope_index scope)
{
    if (qualified) {
        if (!known)
            return true;
        name_kind found = names.lookup_qualified(scope, name);
        if (found == name_kind::not_declared)
            return true;
        return is_template_kind(found);
    }
    if (names.declared_as_member_template(name))
        return true;
    return names.lookup_unqualified(name) == name_kind::template_name;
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
node_index parser::id_expression(bool member)
{
    size_t mark = begin_node();
    token_index first = position;
    scope_index scope = 0;
    bool known = true;
    node_index qualifier = 0;
    unsigned end = 0;
    if (member && at(standard_keyword::template_) && at_identifier(1) &&
        at(preprocessing_op_or_punc::LESS, 2) && (end = angle_group_end(2)) &&
        at(preprocessing_op_or_punc::COLON_COLON, end)) {
        /* . template simple-template-id :: unqualified-id: a member of a
           class template's specialization named in the object's class */
        size_t qualifier_mark = begin_node();
        token_index qualifier_first = position;
        add_token();
        size_t id_mark = begin_node();
        token_index id_first = position;
        add_token();
        template_id_rest(id_mark, id_first, syntax_kind::simple_template_id);
        if (failed())
            return 0;
        add_token(); /* :: */
        qualifier = finish_node(syntax_kind::nested_name_specifier,
                                qualifier_mark, qualifier_first);
        known = false;
        qualifier_dependent = false;
    } else if (nested_name_specifier_follows(0) ||
               at(standard_keyword::decltype_)) {
        qualifier = nested_name_specifier(&scope, &known, false, member);
        if (failed())
            return 0;
    }
    /* [temp.names]/4: "A < is interpreted as the delimiter of a
       template-argument-list if it follows a name that is not a
       conversion-function-id and ... that is preceded by the keyword
       template" */
    bool template_keyword = false;
    if (at(standard_keyword::template_)) {
        if (!qualifier && !member)
            return expected("an id-expression", "expr.prim.id");
        add_token();
        template_keyword = true;
        if (!at_identifier() && !at(standard_keyword::operator_))
            return expected("a template-id after template", "temp.names");
    }
    bool dependent_qualifier = qualifier && qualifier_dependent;
    if (at(standard_keyword::operator_)) {
        operator_unqualified_id();
        if (failed())
            return 0;
    } else if (at(preprocessing_op_or_punc::TILDE) && (qualifier || member)) {
        size_t tilde_mark = begin_node();
        token_index tilde_first = position;
        add_token();
        if (at(standard_keyword::decltype_)) {
            decltype_specifier();
            if (failed())
                return 0;
        } else if (at_identifier()) {
            size_t id_mark = begin_node();
            token_index id_first = position;
            add_token();
            if (at(preprocessing_op_or_punc::LESS)) {
                /* ~ simple-template-id names the destructor of a
                   specialization ([class.dtor]/1) */
                template_id_rest(id_mark, id_first,
                                 syntax_kind::simple_template_id);
                if (failed())
                    return 0;
            }
        } else {
            return expected("a type-name or decltype-specifier after '~'",
                            "expr.prim.id.unqual");
        }
        finish_node(syntax_kind::unqualified_id, tilde_mark, tilde_first);
    } else if (at_identifier()) {
        uint32_t name = tokens.identifier(position);
        name_kind kind = name_kind::not_declared;
        if (!member && known) {
            if (qualifier)
                kind = names.lookup_qualified(scope, name);
            else
                kind = names.lookup_unqualified(name);
        }
        size_t id_mark = begin_node();
        token_index id_first = position;
        add_token();
        /* (a name declared nowhere is analysis's to diagnose) */
        if (kind == name_kind::not_declared && !template_keyword &&
            (qualifier || member || !known || !undeclared_for_certain(name)))
            unknown_name = true;
        /* [temp.names]/5: "A name prefixed by the keyword template shall be
           a template-id or the name shall refer to a class template or an
           alias template": after . or -> it names a member, never a class
           template in an expression */
        if (template_keyword && member && !qualifier &&
            !at(preprocessing_op_or_punc::LESS))
            return expected("a template-argument-list after a member name "
                            "prefixed by template",
                            "temp.names");
        if (at(preprocessing_op_or_punc::LESS)) {
            if (template_keyword ||
                (known && !member && is_template_kind(kind))) {
                template_id_rest(id_mark, id_first,
                                 syntax_kind::simple_template_id);
                if (failed())
                    return 0;
            } else if (known && !member && !qualifier &&
                       names_template(kind, false, false)) {
                /* [temp.names]/2: "A name is also considered to refer to a
                   template if it is an unqualified-id followed by a < and
                   name lookup either finds one or more functions or finds
                   nothing" (P0846R0, C++20) */
                template_id_rest(id_mark, id_first,
                                 syntax_kind::simple_template_id);
                if (failed())
                    return 0;
            } else if ((member || !known ||
                        (qualifier && kind == name_kind::not_declared)) &&
                       !dependent_qualifier &&
                       (!member || member_name_may_be_template(
                                       name, qualifier != 0, known, scope))) {
                bool maybe_var =
                    member && names.declared_as_member_variable_template(name);
                /* [temp.names]/3: a member function template named without
                   a call (g.f<3>, as an argument or an initializer) is
                   followed by a token that ends the expression, which no
                   comparison a < b > ... can be */
                bool ends_expression = false;
                if (member && !maybe_var &&
                    names.declared_as_member_template(name)) {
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
                    tentative_parse attempt(*this);
                    template_id_rest(id_mark, id_first,
                                     syntax_kind::simple_template_id);
                    if (!failed() &&
                        (at(preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
                         at(preprocessing_op_or_punc::COLON_COLON) ||
                         (maybe_var &&
                          peek().kind == token_kind::operator_or_punctuator) ||
                         (ends_expression && ends_expression_at(0)))) {
                        attempt.commit();
                        unknown_name = false;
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
    return finish_node(syntax_kind::qualified_id, mark, first);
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
node_index parser::declarator_id(declarator_facts &facts)
{
    /* [dcl.decl]/4: declarator-id: ..._opt id-expression, a function
       parameter pack ([temp.variadic]/3) */
    if (at(preprocessing_op_or_punc::ELLIPSIS)) {
        if (!tokens.files.behavior.has(language_feature::variadic_templates))
            return beyond_this_step();
        add_token();
        facts.pack = true;
    }
    size_t mark = begin_node();
    token_index first = position;
    scope_index scope = 0;
    bool known = false;
    node_index qualifier = nested_name_specifier(&scope, &known);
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
        (names.kind_of(scope) == scope_kind::class_ ||
         (names.kind_of(scope) == scope_kind::namespace_ &&
          (names.kind_of(names.current()) == scope_kind::namespace_ ||
           (names.kind_of(names.current()) == scope_kind::template_parameter &&
            names.kind_of(names.nearest_namespace_or_block()) ==
                scope_kind::namespace_))))) {
        facts.has_member_of = true;
        facts.member_of = scope;
    }
    bool dependent_qualifier = qualifier && qualifier_dependent;
    uint32_t qualifier_name = last_qualifier_name;
    bool template_keyword = qualifier && accept(standard_keyword::template_);
    node_index unqualified = 0;
    size_t id_mark = begin_node();
    if (at(standard_keyword::operator_)) {
        unqualified = operator_unqualified_id();
        if (failed())
            return 0;
    } else if (at(preprocessing_op_or_punc::TILDE)) {
        /* ~ type-name: a destructor ([class.dtor]) */
        size_t tilde_mark = begin_node();
        add_token();
        if (at(standard_keyword::decltype_))
            return beyond_this_step();
        if (!at_identifier())
            return expected("a type-name after '~'", "expr.prim.id.unqual");
        add_token();
        unqualified = finish_node(syntax_kind::unqualified_id, tilde_mark,
                                  facts.id_first);
    } else if (at_identifier()) {
        if (!qualifier)
            facts.name = tokens.identifier(position);
        add_token();
    } else {
        return expected("an identifier", "expr.prim.id.unqual");
    }
    (void)unqualified;
    if (at(preprocessing_op_or_punc::LESS) && dependent_qualifier &&
        !template_keyword)
        return violates("template before a dependent template-name",
                        "temp.names", position - 1);
    /* [class.qual]/2: the name of a constructor after its class's
       nested-name-specifier names the constructor: no template-arguments */
    if (at(preprocessing_op_or_punc::LESS) && qualifier && !unqualified &&
        tokens[position - 1].kind == token_kind::identifier &&
        tokens.identifier(position - 1) == qualifier_name)
        return violates("no template-argument-list after a constructor's "
                        "name",
                        "class.qual", position);
    if (at(preprocessing_op_or_punc::LESS)) {
        /* a template-id: an explicit specialization's or a partial
           specialization's name ([temp.expl.spec], [temp.spec.partial]),
           which declares no new name */
        syntax_kind kind = syntax_kind::template_id;
        if (tokens[facts.id_first].kind == token_kind::identifier &&
            unqualified == 0)
            kind = syntax_kind::simple_template_id;
        template_id_rest(id_mark, facts.id_first, kind);
        if (failed())
            return 0;
        facts.template_id = true;
        facts.name = 0;
    }
    facts.id_last = position - 1;
    if (!qualifier)
        return 0; /* an unqualified-id passes through */
    facts.qualified_id = true;
    return finish_node(syntax_kind::qualified_id, mark, first);
}

/* ---- semantic analysis ---------------------------------------------- */

/*
 * [expr.prim.id.unqual]/2: "The result is the entity denoted by the
 * identifier. ... Otherwise, the type of the expression is the type of the
 * result. ... The expression is an lvalue if the
 * entity is a function, variable, structured binding, data member, or
 * template parameter object and a prvalue otherwise".  Unqualified lookup
 * ([basic.lookup.unqual]) finds the declaration; a name it does not find
 * may be one a declaration analysis has no rules for declares, or a
 * function argument-dependent lookup would find ([basic.lookup.argdep]).
 */
/* whether name, looked up at t, may be declared by a declaration this
   analysis has not bound where it is looked up: a parameter of the
   function declarator analysed ([basic.scope.param]/1: in scope in its
   default arguments, attributes, noexcept-specifier and
   trailing-return-type, which are not always analysed in the parameters'
   scope) or an init-capture of a lambda ([expr.prim.lambda.capture]/6,
   which clang also finds in the lambda-declarator [impl.clang]).  Besides
   the parameters analysis has, the name written earlier in the declaration
   analysed, inside parentheses or brackets and followed by what ends a
   declarator (, ) = [ ]), may be one whose scope the analysis of t was not
   given (a function's attribute, a deduction guide's template-arguments).
   Such a name is not known to be undeclared. */
bool semantic_analysis::may_name_unbound_declaration(token_index t,
                                                     uint32_t name) const
{
    for (const parameter_meaning &p : function_parameters)
        if (p.pack_name == name || (p.id && tokens.identifier(p.id) == name))
            return true;
    for (const capture_record &c : lambda_captures) {
        if (!c.init_capture)
            continue;
        uint32_t captured = c.pack_name;
        if (c.variable)
            captured = entity_table[c.variable].name;
        if (captured == name)
            return true;
    }
    if (!current_declaration)
        return false;
    int depth = 0;
    for (token_index k = current_declaration.first_token(); k < t; k++) {
        if (is_operator(tokens[k],
                        preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
            is_operator(tokens[k], preprocessing_op_or_punc::LEFT_BRACKET))
            depth++;
        else if (is_operator(tokens[k],
                             preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
                 is_operator(tokens[k],
                             preprocessing_op_or_punc::RIGHT_BRACKET))
            depth--;
        if (depth <= 0 || tokens[k].kind != token_kind::identifier ||
            tokens.identifier(k) != name)
            continue;
        const auto &next = tokens[k + 1];
        if (is_operator(next, preprocessing_op_or_punc::COMMA) ||
            is_operator(next, preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
            is_operator(next, preprocessing_op_or_punc::EQUAL) ||
            is_operator(next, preprocessing_op_or_punc::LEFT_BRACKET) ||
            is_operator(next, preprocessing_op_or_punc::RIGHT_BRACKET))
            return true;
    }
    return false;
}

analysis_result semantic_analysis::id_expression(token_index t,
                                                 expression_meaning &m)
{
    uint32_t name = tokens.identifier(t);
    /* [over.over]: the function target_expression chose for the name */
    if (t && t == overload_target_token)
        return named_entity(t, overload_target_choice, m);
    lookup_result found = lookup_unqualified(name, lookup_filter::any);
    if (found.ambiguous && found.naming_class)
        return ambiguous_member_name(t);
    if (found.ambiguous)
        return ill_formed_at_token(t,
                                   "a name found in two different namespaces "
                                   "whose declarations do not declare the "
                                   "same entity is ill-formed",
                                   "namespace.udir");
    entity_index e = found.entity;
    if (!e && found.unknown_entity) {
        const entity &ue = entity_table[found.unknown_entity];
        if (ue.kind == entity_kind::none && ue.argument_bound &&
            type_table[ue.type.unqualified()].kind ==
                type_kind::pointer_to_member) {
            m.type = ue.type;
            m.category = value_category::prvalue;
            if (ue.value)
                m.node = expression_node(semantic_kind::member_pointer, m, t,
                                         static_cast<uint32_t>(ue.value));
            else
                m.node = expression_node(semantic_kind::constant, m, t, 0);
            return analysis_result::well_formed;
        }
        /* [temp.param]/8: a std::nullptr_t parameter's name is a prvalue
           of the null pointer value ([basic.fundamental]) */
        if (ue.kind == entity_kind::none && ue.argument_bound &&
            fundamental_of(ue.type) == fundamental_type::std_nullptr_t) {
            m.type = qualified_type::make(ue.type.unqualified(), cv_none);
            m.category = value_category::prvalue;
            m.evaluation = constness::constant;
            m.value = 0;
            m.node = expression_node(semantic_kind::constant, m, t, 0);
            return analysis_result::well_formed;
        }
        if (ue.kind == entity_kind::none && ue.argument_bound &&
            address_parameter_type(ue.type))
            return address_parameter(t, found.unknown_entity, m);
    }
    if (!e && !found.unknown)
        e = library_builtin(name);
    /* [lex.name]/3: a name spelled __builtin_ is the implementation's; a
       scope with names analysis did not follow (found.unknown with no
       entity) does not declare it */
    if (!e && !found.ambiguous && found.unknown && !found.unknown_entity &&
        builtin_spelled(name))
        e = library_builtin(name);
    if (!e)
        e = allocation_builtin(name);
    /* [basic.lookup.unqual]/1: the scopes were searched in order and none
       has the name (no scope had names analysis did not follow); a call's
       argument-dependent lookup ([basic.lookup.argdep]/1) found nothing
       either: the program is ill-formed, as clang says "use of undeclared
       identifier" [impl.clang] */
    bool callee = t && t == overloaded_callee;
    bool adl_applies = callee && callee_has_arguments;
    /* [lex.name]/3: a name of clang's builtins (by its __has_builtin
       answers) is the implementation's, which this front end may not
       have: not known to be undeclared */
    size_t spelled_length = 0;
    const char *spelled =
        tokens.pp.identifier_spelling(name - 1, &spelled_length);
    bool implementation_name =
        !e &&
        (builtin_spelled(name) ||
         clang_has_builtin(tokens.files.behavior, spelled, spelled_length));
    /* [ext:clang_builtin_functions] an x86 builtin elsewhere is undeclared, as clang */
    if (!e && spelled_length > 15 && !memcmp(spelled, "__builtin_ia32_", 15) &&
        !x86_64_target())
        return ill_formed_at_token(t, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    /* (an arm builtin on x86-64 too) */
    if (!e && spelled_length > 14 && !memcmp(spelled, "__builtin_arm_", 14) &&
        x86_64_target())
        return ill_formed_at_token(t, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    bool called = callee && !implementation_name;
    /* (a name that is no call's in an instantiation: [temp.res]/10 makes
       the template's definition ill-formed, which clang diagnoses there,
       not in the declaration that instantiates it [impl.clang]; this
       front end does not analyse the definition alone) */
    bool non_call_in_instantiation = !callee && instantiation_depth;
    /* [temp.res]/10: "If a name does not depend on a template-parameter
       ..., a declaration (or set of declarations) for that name shall be
       in scope at the point where the name appears in the template
       definition": only a variable declared after the template has it */
    if (!e && found.unknown && found.declared_late && !callee)
        return ill_formed_at_token(t,
                                   "a name that does not depend on a "
                                   "template-parameter shall be declared "
                                   "before the template definition",
                                   "temp.res");
    if (!e && !found.unknown && !found.ambiguous && !implementation_name &&
        !adl_applies && !declaration_not_parsed_seen &&
        !non_call_in_instantiation && !may_name_unbound_declaration(t, name))
        return ill_formed_at_token(t, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    if (!e) {
        analysis_result r =
            not_supported(current_declaration,
                          unknown_name_subclause(found, "basic.lookup.unqual"));
        /* a builtin of clang's that this front end has not (its name is
           the implementation's, [lex.name]/3), or the name that has no
           declaration analysis knows: the error names it */
        if (builtin_spelled(name))
            name_unsupported_detail(t, "is a compiler builtin this front end "
                                       "does not have");
        else if (adl_applies && !found.unknown)
            name_unsupported_detail(t, "is called with arguments and has no "
                                       "declaration by unqualified lookup: "
                                       "argument-dependent lookup found "
                                       "none either");
        else if (!called && !found.unknown)
            name_unsupported_detail(t, "is no call's name and has no "
                                       "declaration the analysis knows: no "
                                       "scope has it");
        else
            name_lookup_detail(t, found);
        return r;
    }
    return named_entity(t, e, m);
}

/*
 * [temp.param]/8: "An id-expression naming a non-type template-parameter
 * of class type T denotes a static storage duration object ...; otherwise
 * ... it denotes a prvalue", and of a reference type the object or function
 * referred to ([temp.arg.nontype]/2): an instantiation's name of a pointer
 * parameter is the address of its argument's entity (or the null pointer),
 * of a reference parameter that entity.  Access was checked where the
 * argument was written.
 */
analysis_result semantic_analysis::address_parameter(token_index t,
                                                     entity_index parameter,
                                                     expression_meaning &m)
{
    qualified_type to = entity_table[parameter].type;
    const struct type record = type_table[to.unqualified()];
    bool reference = record.kind == type_kind::lvalue_reference;
    entity_index e = entity_index_in(entity_table[parameter].value);
    if (!e) {
        m.type = to;
        m.category = value_category::prvalue;
        m.evaluation = constness::constant;
        m.value = 0;
        m.node = expression_node(semantic_kind::constant, m, t, 0);
        return analysis_result::well_formed;
    }
    used(t, e);
    qualified_type object = entity_table[e].type;
    const struct type declared = type_table[object.unqualified()];
    m.type = object;
    if (reference)
        m.type = record.operand;
    m.category = value_category::lvalue;
    m.entity = e;
    m.evaluation = constness::constant;
    m.node = expression_node(semantic_kind::entity, m, t, e.index());
    if (reference) {
        m.entity = 0;
        m.evaluation = constness::unknown;
        return analysis_result::well_formed;
    }
    /* (an array argument's pointer is to its first element, unless the
       parameter points to the array) */
    if (declared.kind == type_kind::array && !similar(record.operand, object)) {
        VTRY(r, operand_value(current_declaration, m));
    } else {
        address_of_glvalue(t, m);
    }
    /* [temp.arg.nontype]/2: the argument converted to the parameter's type
       ([conv.qual], [conv.fctptr]) */
    if (m.type.unqualified() != to.unqualified()) {
        m.type = qualified_type::make(to.unqualified(), cv_none);
        converted(m, conversion_kind::qualification_cast);
    }
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::named_entity(token_index t, entity_index e,
                                                expression_meaning &m,
                                                bool record_use)
{
    if (entity_table[e].kind == entity_kind::none)
        return not_supported_because(
            current_declaration,
            unknown_name_subclause(e, "basic.lookup.unqual"),
            "a name of an entity of unknown kind");
    /* [over.over]/1: a name of member function templates and functions,
       used without a call (a call weighs them: member_template_call): the
       function its target selects, template arguments deduced
       ([temp.deduct.funcaddr]), is not analysed */
    if (entity_table[e].details().member_templates)
        return not_supported_because(
            current_declaration, "over.over",
            "a member function template named without a call");
    /* [over.over]: the function target_expression chose for the name */
    bool chosen = t && t == overload_target_token;
    if (chosen)
        e = overload_target_choice;
    /* [over.over]/1 (below): an overload set's name names no one function */
    if ((entity_table[e].kind != entity_kind::function ||
         !entity_table[e].details().next_overload || t == overloaded_callee ||
         chosen) &&
        record_use)
        used(t, e);
    if (entity_table[e].kind == entity_kind::enumerator)
        return enumerator_value(t, e, m);
    if (contains_placeholder(entity_table[e].type)) {
        VTRY(r, undeduced_use(t, e));
    }
    if (entity_table[e].kind == entity_kind::structured_binding)
        return structured_binding_use(t, e, m);
    complete_static_member_array(e);
    const entity &x = entity_table[e];
    if (x.kind != entity_kind::variable && x.kind != entity_kind::function)
        return not_supported_because(
            current_declaration, "expr.prim.id",
            "a name that is not a variable or function used as an expression");
    /* [over.over]/1: "An id-expression whose terminal name refers to an
       overload set S and that appears without arguments is resolved to a
       function, a pointer to function, or a pointer to member function for
       a specific function that is chosen from a set of functions selected
       from S determined based on the target type required in the context":
       not analysed; the name of a function called is [over.call.func]'s */
    if (x.kind == entity_kind::function && x.details().next_overload &&
        t != overloaded_callee && !chosen)
        return not_supported_because(
            current_declaration, "over.over",
            "an overloaded function named without a call or a chosen target");
    /* [dcl.fct.def.delete]/2 (of an overload set or unqualified call subject
       to ADL: the function chosen, resolve_call / call_function) */
    if (x.kind == entity_kind::function &&
        ((!x.details().next_overload && t != overloaded_callee) || chosen)) {
        VTRY(r, deleted_use(t, e));
    }
    if (x.kind == entity_kind::variable) {
        VTRY(r, unavailable_use(t, e));
    }
    if (x.nonstatic_member)
        return implicit_member_access(t, e, m);
    /* [class.access]/4: of an overload set called, the function selected
       is checked (call_function) */
    if (x.enclosing &&
        entity_table[x.enclosing].kind == entity_kind::class_type &&
        !overload_set_called(t, e) && !accessible(e))
        return ill_formed_at_token(t,
                                   "a private or protected member's name can "
                                   "be used only by members and friends of "
                                   "the class in which it is declared",
                                   "class.access");
    if (x.bound_unknown)
        /* (the initializer analysis has no rules for yet) */
        return not_supported_because(
            current_declaration, "dcl.init",
            "a use of an array variable of unknown bound");
    bool deferred_use = false;
    entity_index not_odr_usable_in = {};
    qualified_type captured_view;
    m.category = value_category::lvalue;
    m.type = x.type;
    m.entity = e;
    /* the address of an object or function with static storage duration
       is a constant ([expr.const]/11) */
    m.evaluation = constness::constant;
    /* a variable with automatic storage duration has no constant address;
       reading one usable in constant expressions is still a constant
       ([expr.const]/3) */
    /* [basic.stc.thread]: nor has an object of thread storage duration:
       each thread has its own */
    if (x.automatic || x.c11_thread_local)
        m.evaluation = constness::unknown;
    /* [dcl.fct.default]/7: "A local variable shall not appear as a
       potentially-evaluated expression in a default argument" (a const
       object or a reference may be no odr-use: not decided here) */
    bool evaluated_in_default =
        unevaluated == default_argument_unevaluated && !current_lambda();
    if (init_capture_in_default)
        evaluated_in_default = unevaluated == 0;
    if (x.automatic && default_argument_function &&
        default_argument_unevaluated && evaluated_in_default &&
        e < default_argument_entities_from && !x.type.cv() &&
        type_table[x.type.unqualified()].kind != type_kind::lvalue_reference &&
        type_table[x.type.unqualified()].kind != type_kind::rvalue_reference)
        return ill_formed_at_token(t,
                                   "a local variable shall not appear as a "
                                   "potentially-evaluated expression in a "
                                   "default argument",
                                   "dcl.fct.default");
    if (x.automatic && function_state.active) {
        /* [basic.def.odr]/10: a local entity of an enclosing function
           (named in a local class's member function) is not odr-usable
           there: "If a local entity is odr-used in a declarative region in
           which it is not odr-usable, the program is ill-formed".  Whether
           this use is an odr-use (unevaluated, or a constant read) is not
           analysed.  In a lambda's compound-statement it is captured
           (captured_entity) */
        entity_index s = x.enclosing;
        while (s && entity_table[s].kind == entity_kind::block_scope)
            s = entity_table[s].enclosing;
        if (s && entity_table[s].kind == entity_kind::function &&
            s != function_state.function) {
            if (!current_lambda()) {
                /* a non-const object of a non-reference type, named in an
                   evaluated operand, is odr-used ([basic.def.odr]/5: no
                   constant read, no unevaluated operand) */
                const type_kind kind = type_table[x.type.unqualified()].kind;
                if (!unevaluated && !x.type.cv() &&
                    kind != type_kind::lvalue_reference &&
                    kind != type_kind::rvalue_reference &&
                    kind != type_kind::dependent)
                    return ill_formed_at_token(
                        t,
                        "if a local entity is odr-used in a declarative "
                        "region in which it is not odr-usable, the program "
                        "is ill-formed",
                        "basic.def.odr");
                /* [basic.def.odr]/4: a variable usable in constant
                   expressions of a fundamental or enumeration type whose
                   value is read is not odr-used: decided when the body
                   is analysed (resolve_not_odr_usable_uses) */
                const bool known_constant = x.usable == constness::constant &&
                                            (kind == type_kind::fundamental ||
                                             kind == type_kind::enumeration);
                if (!unevaluated && !forced_odr_use && known_constant) {
                    deferred_use = true;
                    not_odr_usable_in = function_state.function;
                } else {
                    return not_supported_because(
                        current_declaration, "basic.def.odr",
                        "a use of an enclosing function's local outside a "
                        "lambda");
                }
            } else {
                /* [ext:clang_vla] a variable length array of the enclosing
                   function (captured by reference, or its sizeof): its bound
                   is kept in that function's frame */
                if (has_variable_bound(x.type))
                    return not_supported_because(
                        current_declaration, "expr.prim.lambda.capture",
                        "an enclosing local array of "
                        "variable bound used in a lambda");
                /* [basic.def.odr]/5: a reference usable in constant
                   expressions is not odr-used: the name designates the
                   variable it is bound to (unless the lambda captures it by
                   name) */
                if (x.details().constant_referent && !forced_odr_use &&
                    !captured_by_name(e))
                    return named_entity(t, x.details().constant_referent, m,
                                        record_use);
                bool plain = false;
                VTRY(r, captured_entity(t, e, m, deferred_use, plain));
                if (!plain)
                    return analysis_result::well_formed;
                if (unevaluated && !deferred_use) {
                    /* [expr.prim.lambda.capture]/12: in an unevaluated operand
                       the name has the type of the member that would capture
                       it (decltype((x)) is const float& in a lambda that is
                       not mutable) */
                    qualified_type seen = enclosing_capture_type(
                        e, lambdas.size(), lambda_captures.size());
                    const struct type declared = type_table[seen.unqualified()];
                    if (declared.kind == type_kind::lvalue_reference ||
                        declared.kind == type_kind::rvalue_reference)
                        seen = declared.operand;
                    captured_view = seen;
                }
            }
        }
        /* [expr.prim.lambda.capture]/6: an init-capture's name designates
           its member */
        if (x.details().capture_member)
            return closure_member(t, x.details().capture_member, m);
        /* in the lambda-declarator, of the lambda-expression in the body
           of which the name will be a member's: the type as captured */
        if (declaring_lambda && unevaluated && s == function_state.function) {
            lambdas.append(*declaring_lambda);
            qualified_type seen = enclosing_capture_type(
                e, lambdas.size(), lambda_captures.size());
            lambdas.resize(lambdas.size() - 1);
            const struct type declared = type_table[seen.unqualified()];
            if (declared.kind == type_kind::lvalue_reference ||
                declared.kind == type_kind::rvalue_reference)
                seen = declared.operand;
            captured_view = seen;
            declared_view_used = true;
        }
    }
    const struct type record = type_table[x.type.unqualified()];
    if (record.kind == type_kind::lvalue_reference ||
        record.kind == type_kind::rvalue_reference) {
        /* [expr.type]/1: "If an expression initially has the type
           "reference to T", the type is adjusted to T prior to any further
           analysis." */
        m.type = record.operand;
        m.entity = 0;
        /* [expr.const]/5.12: a reference is usable only with "a preceding
           initialization": not modelled */
        m.evaluation = constness::unknown;
    }
    if (captured_view.unqualified())
        m.type = captured_view;
    m.node = expression_node(semantic_kind::entity, m, t, e.index());
    if (deferred_use) {
        pending_use u;
        u.node = m.node;
        u.variable = e;
        u.at = t;
        u.lambda_depth = lambdas.size();
        u.this_entity = function_state.this_entity;
        u.not_odr_usable_in = not_odr_usable_in;
        pending_uses.append(u);
    }
    return analysis_result::well_formed;
}

/*
 * [expr.prim.id.qual]/1:
 *
 *     qualified-id:
 *         nested-name-specifier template_opt unqualified-id
 *
 * /2: "A nested-name-specifier that denotes a class, optionally followed by
 * the keyword template, and then followed by the name of a member of
 * either that class or one of its base classes, is a qualified-id ... The
 * result is the member.  The type of the result is the type of the member.
 * The result is an lvalue if the member is a static member function or a
 * data member and a prvalue otherwise."  /3: "A nested-name-specifier that
 * denotes a namespace ... followed by the name of a member of that
 * namespace (or the name of a member of a namespace made visible by a
 * using-directive), is a qualified-id ... The result is the member. ... The
 * result is an lvalue if the member is a function, a variable, or a
 * structured binding ([dcl.struct.bind]) and a prvalue otherwise."  /4: "A
 * nested-name-specifier that denotes an enumeration ([dcl.enum]), followed
 * by the name of an enumerator of that enumeration, is a qualified-id that
 * refers to the enumerator."
 *
 * The name after the nested-name-specifier is looked up in the scope it
 * nominates ([basic.lookup.qual]); in a member function a non-static
 * member so named is a class member access as an unqualified name is
 * ([class.mfct.non-static]/2).
 */
analysis_result semantic_analysis::qualified_id(QualifiedId n,
                                                expression_meaning &m)
{
    if (n.size() >= 2 && n[0].is(syntax_kind::nested_name_specifier) &&
        n[n.size() - 1].is(syntax_kind::simple_template_id) &&
        (n.size() == 2 ||
         (n.size() == 3 && n[1].is(standard_keyword::template_))))
        return qualified_template_id(n, m);
    if (n.size() != 2 || !n.nested_name_specifier())
        return not_supported_because(n, "expr.prim.id.qual",
                                     "a qualified-id of an unhandled form");
    VTRY_VALUE(scope, nested_name_specifier(n.nested_name_specifier()));
    token_index t = 0;
    uint32_t name = 0;
    if (n.identifier()) {
        t = n.identifier().token();
        name = tokens.identifier(t);
    } else if (auto function = n[1].operator_function_id()) {
        declarator_meaning function_name;
        VTRY(or_, operator_function_id(function, function_name));
        t = function_name.id;
        name = tokens.identifier(t);
    } else {
        return ill_formed(n,
                          "a qualified-id ending in neither an "
                          "identifier nor an operator name",
                          "expr.prim.id.qual");
    }
    entity_index c = scope.entity;
    if (auto enumeration = as_enumeration(c)) {
        /* an unscoped enumeration's enumerators are bound in it as well as
           in its enclosing scope (enum_specifier) */
        entity_index e = entity_table.find(c, name);
        if (!e || entity_table[e].kind != entity_kind::enumerator) {
            if (!enumeration->complete())
                return not_supported_because(
                    n, "dcl.enum",
                    "an enumerator not found in an enum without a fixed "
                    "underlying type");
            return ill_formed_at_token(t,
                                       "a nested-name-specifier that denotes "
                                       "an enumeration shall be followed by "
                                       "the name of an enumerator of that "
                                       "enumeration",
                                       "expr.prim.id.qual");
        }
        used(t, e);
        m = expression_meaning();
        return enumerator_value(t, e, m);
    }
    if (t && t == overload_target_token) {
        if (is_namespace(c))
            return named_entity(t, overload_target_choice, m);
        return class_member_value(n, t, overload_target_choice, m);
    }
    if (!is_namespace(c) &&
        name == operator_name(preprocessing_op_or_punc::EQUAL)) {
        VTRY(declared, named_assignment_operators(c, n));
    }
    lookup_result found = lookup_qualified(c, name, lookup_filter::any);
    Access introduced = Access::public_;
    if (!is_namespace(c) && entity_table[c].kind == entity_kind::class_type &&
        entity_table.bound_by_using_access(c, name, introduced)) {
        using_named x;
        x.at = t;
        x.naming = c;
        using_named_members.append(x);
    }
    if (found.ambiguous && found.naming_class)
        return ambiguous_member_name(t);
    if (found.ambiguous)
        /* [namespace.qual]/3: "if the use of m is not one that allows a
           unique declaration to be chosen from S(X, m), the program is
           ill-formed" */
        return ill_formed_at_token(t,
                                   "the use of a name is ill-formed if it "
                                   "does not allow a unique declaration to "
                                   "be chosen from those found in the "
                                   "namespaces",
                                   "namespace.qual");
    /* [over.over]/1: the name of a class's member function templates or
       overloaded functions, with no call: an overload set kept as its
       name's token, whose target type chooses (a specialization's
       S<int>::f, which no plain-name qualifier chain finds) */
    /* (not the operand of &, a pointer to member's: [expr.unary.op]/4) */
    token_index first = first_token(n);
    bool address_of =
        first.index() &&
        tokens[first - 1].kind == token_kind::operator_or_punctuator &&
        preprocessing_op_or_punc_primary(tokens[first - 1].op_or_punc) ==
            preprocessing_op_or_punc::AMPERSAND;
    if (found.unknown && !found.entity && t && t != overloaded_callee &&
        !is_namespace(c) && !address_of) {
        function_set set;
        if (scoped_function_set(c, t, set)) {
            OverloadQualifier q;
            q.at = t;
            q.scope = c;
            overload_qualifiers.append(q);
            m = expression_meaning();
            m.overload_name = t;
            return analysis_result::well_formed;
        }
    }
    if (found.unknown)
        return not_supported_because(
            n, "over", "a qualified name whose lookup has an unknown result");
    entity_index e = found.entity;
    if (is_namespace(c)) {
        /* [namespace.qual]/3: "if S(X, m) is the empty set, the program is
           ill-formed"; a name not found may be one a declaration analysis
           has no rules for declares */
        if (!e && !c && builtin_spelled(name))
            /* [lex.name]/3: a name spelled __builtin_ is the
               implementation's, declared at global namespace scope as
               [impl.clang] clang does, so ::__builtin_copysignl names it */
            e = library_builtin(name);
        if (!e)
            return not_supported_because(
                n, "basic.lookup.qual",
                "a name not found in the nominated namespace");
        m = expression_meaning();
        return named_entity(t, e, m);
    }
    if (!e && name == operator_name(preprocessing_op_or_punc::EQUAL))
        /* [class.copy.assign]/2: the implicitly-declared assignment
           operators are declared only when not trivial */
        return not_supported_because(
            n, "class.copy.assign",
            "naming an assignment operator that has not been declared");
    if (!e)
        /* [class.qual]/1: the name after it is looked up in the class
           ([class.member.lookup]): finding nothing, clang's "no member
           named" */
        return ill_formed_at_token(t,
                                   "a qualified name shall name a member of "
                                   "the class its nested-name-specifier "
                                   "nominates",
                                   "basic.lookup.qual");
    if (entity_table[e].kind != entity_kind::function ||
        !entity_table[e].details().next_overload || t == overloaded_callee)
        used(t, e);
    if (entity_table[e].kind == entity_kind::enumerator) {
        /* [namespace.udecl]/19: one a using-enum-declaration introduced
           has its access in the naming class */
        entity_index through = 0;
        if (entity_table.bound_by_using(c, name))
            through = c;
        if (!accessible(e, through))
            return ill_formed_at_token(t,
                                       "a private or protected member's name "
                                       "can be used only by members and "
                                       "friends of the class in which it is "
                                       "declared",
                                       "class.access");
        m = expression_meaning();
        return enumerator_value(t, e, m);
    }
    const entity &x = entity_table[e];
    if (x.details().member_templates)
        /* [over.over]/1 (named_entity) */
        return not_supported_because(
            n, "over.over",
            "a qualified name of a member function template without a call");
    /* [over.over]/1, [dcl.fct.def.delete]/2 (named_entity) */
    if (x.kind == entity_kind::function && x.details().next_overload &&
        t != overloaded_callee)
        return not_supported_because(
            n, "over.over",
            "a qualified overloaded function name without a call");
    return class_member_value(n, t, e, m);
}

/*
 * [expr.prim.id.qual]/2 with [temp.names]/1: C::f<A> or C::template f<A>,
 * a template-id naming the one member function template of the class's
 * name, every template argument explicit and none dependent
 * ([temp.arg.explicit]/4): the specialization is the member named, used
 * as C::f is (&C::f<A>: a pointer to member, [expr.unary.op]/4, of a
 * non-static one).  Several templates of the name, or arguments left to
 * deduce from a target type ([temp.deduct.funcaddr]), are [over.over]'s.
 */
analysis_result semantic_analysis::qualified_template_id(SyntaxRef n,
                                                         expression_meaning &m)
{
    SyntaxElement id = n[n.size() - 1];
    if (id.size() < 3 || !id[0].is_identifier())
        return not_supported_because(
            n, "temp.names",
            "a qualified template-id without an identifier and arguments");
    VTRY_VALUE(scope, nested_name_specifier(n[0]));
    token_index t = id[0].token();
    if (is_namespace(scope.entity)) {
        lookup_result x = lookup_qualified(scope.entity, tokens.identifier(t),
                                           lookup_filter::any);
        if (x.ambiguous)
            return ill_formed_at_token(t,
                                       "the use of a name is ill-formed if it "
                                       "does not allow a unique declaration to "
                                       "be chosen from those found in the "
                                       "namespaces",
                                       "namespace.qual");
        entity_index named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (template_ref ct = concept_of(named))
            return concept_id(id, ct, m);
        if (template_ref vt = variable_template_of(named))
            return variable_template_id_of(id, vt, m);
        /* [namespace.qual] N::f<A>: a function template's specialization,
           as f<A> (function_template_id_value) */
        if (template_ref ft = function_template_of(x.unknown_entity))
            return function_template_id_value(n, ft, m);
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a template-id in a scope where no template is found for it");
    }
    if (entity_table[scope.entity].kind != entity_kind::class_type)
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a qualified template-id in a scope that is not a class");
    lookup_result x = lookup_qualified(scope.entity, tokens.identifier(t),
                                       lookup_filter::any);
    entity_index held = 0;
    if (x.unknown && !x.entity && !x.ambiguous) {
        if (template_ref vt = variable_template_of(x.unknown_entity))
            return variable_template_id_of(id.index(), vt, m);
        if (member_function_template_of(x.unknown_entity))
            held = x.unknown_entity;
    } else if (x.entity && !x.ambiguous &&
               entity_table[x.entity].details().member_templates)
        held = member_templates_of(x.entity);
    owned_array<template_ref> group;
    if (held)
        function_template_overloads(held, group);
    /* ([namespace.memdef]/3: a friend declaration is not found by an
       unqualified lookup) */
    owned_array<template_ref> found_templates;
    for (template_ref t2 : group)
        if (!function_templates[t2].friend_declaration)
            found_templates.append(t2);
    group = static_cast<owned_array<template_ref> &&>(found_templates);
    /* [temp.deduct]/8: a class with no member of the name (T::template
       f<T> in a requires-expression) */
    if (group.empty() && !x.ambiguous && !x.unknown && !x.entity &&
        !x.unknown_entity)
        return ill_formed(n,
                          "a qualified name shall name a member of the class "
                          "its nested-name-specifier nominates",
                          "class.qual");
    entity_index e = 0;
    VTRY(specialized, member_template_specialization(n, id, t, group, e));
    return class_member_value(n, t, e, m);
}

/*
 * [temp.arg.explicit]/4 with [over.over]/2: the one specialization the
 * template-id id (at the name's token t) names among the member function
 * templates group, every template argument explicit and none dependent,
 * in e; n is the expression it is part of (C::f<A>, a.f<A>).
 */
analysis_result semantic_analysis::member_template_specialization(
    SyntaxRef n, SyntaxElement id, token_index t,
    owned_array<template_ref> &group, entity_index &e)
{
    analysis_result r = analysis_result::well_formed;
    /* [temp.arg.explicit]/3, [over.over]/2: of several templates, those
       the written arguments do not fit (a non-type argument of another
       type: V8Console::call<&V8Console::memoryGetterCallback>, overloaded
       by the member pointer's signature) are no candidates; when the
       arguments give every parameter of the one left, it is named */
    if (group.size() > 1) {
        owned_array<SyntaxElement> text;
        owned_array<bool> text_expansion;
        VTRY(tr, written_arguments_of(id, text, text_expansion));
        owned_array<template_ref> fitting;
        for (template_ref g : group) {
            if (function_templates[g].parameter_count != text.size())
                continue;
            size_t uses = name_uses.size();
            uint32_t independent = independent_errors;
            uint32_t dependent = dependent_errors;
            size_t unsupported_before = unsupported.size();
            substitution_mark mark = mark_substitution();
            owned_array<template_argument> values;
            analysis_result w = analysis_result::well_formed;
            {
                diagnostics_suppressed hush(diagnostics);
                w = explicit_function_arguments(id, g, text, text_expansion,
                                                values);
            }
            name_uses.resize(uses);
            independent_errors = independent;
            dependent_errors = dependent;
            unsupported.resize(unsupported_before);
            (void)undo_substitution(mark);
            if (w == analysis_result::well_formed &&
                values.size() == function_templates[g].parameter_count)
                fitting.append(g);
        }
        if (fitting.size() == 1) {
            group.clear();
            group.append(fitting[0]);
        }
    }
    if (group.size() != 1)
        return not_supported_because(
            n, "over.over",
            "a member template-id naming no template or several");
    template_ref ft = group[0];
    owned_array<SyntaxElement> written;
    owned_array<bool> expansion;
    VTRY_SET(r, written_arguments_of(id, written, expansion));
    const function_template &of = function_templates[ft];
    uint32_t parameters = of.parameter_count;
    bool trailing_pack = parameters && template_parameter_is_pack(
                                           of.first_parameter + parameters - 1);
    owned_array<template_argument> specified;
    for (size_t i = 0; i < written.size(); i++) {
        /* [temp.variadic]/5: a pack expansion's pattern, once per element */
        uint32_t times = 1;
        if (expansion[i]) {
            /* (a substitution failure of the specialization named is not
               all found yet: refused where one decides) */
            if (substituting)
                return not_supported_because(
                    n, "temp.variadic",
                    "a pack expansion in explicit template arguments of a "
                    "member in a substitution");
            token_index first = first_token(written[i]);
            token_index end = first + 1;
            if (!written[i].is_token())
                end = written[i].end_token();
            if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                       preprocessing_op_or_punc::ELLIPSIS))
                end--;
            if (!expansion_count(first, end, times))
                return not_supported_because(
                    n, "temp.variadic",
                    "an explicit argument pack expansion of undetermined "
                    "length");
        }
        for (uint32_t k = 0; k < times; k++) {
            uint32_t position = explicit_argument_position(
                ft, static_cast<uint32_t>(specified.size()));
            if (position == UINT32_MAX)
                return not_supported_because(
                    n, "temp.arg.explicit",
                    "an explicit template argument with no matching parameter");
            template_argument a;
            {
                expansion_scope each(*this, expansion[i], k, true);
                VTRY_SET(r, template_argument_for(id.index(), ft, position,
                                                  written[i], specified.data(),
                                                  a));
            }
            if (depends_on_template_parameter(a.type) || a.template_entity ||
                a.kind == template_argument::kind_t::pack)
                return not_supported_because(
                    n, "temp.dep",
                    "a dependent, template or pack explicit template argument");
            specified.append(a);
        }
    }
    uint32_t fixed = parameters - trailing_pack;
    if (specified.size() < fixed ||
        (!trailing_pack && specified.size() != fixed))
        return not_supported_because(
            n, "over.over", "a template-id not giving every template argument");
    if (trailing_pack) {
        template_argument rest =
            make_pack({specified.data() + fixed,
                       static_cast<uint32_t>(specified.size()) - fixed});
        specified.resize(fixed);
        specified.append(rest);
    }
    VTRY_SET(r, instantiate(n, function_templates[ft].entity, specified.data(),
                            static_cast<uint32_t>(specified.size()), e));
    used(t, e);
    return analysis_result::well_formed;
}

entity_index semantic_analysis::using_naming_class(token_index t) const
{
    for (size_t i = using_named_members.size(); i-- > 0;)
        if (using_named_members[i].at == t)
            return using_named_members[i].naming;
    return 0;
}

/* [class.access.base]/5: the naming class of the qualified-id n, the class
   its nested-name-specifier nominates (0: none, or a dependent one) */
entity_index semantic_analysis::qualified_naming_class(SyntaxRef n)
{
    entity_index naming = {};
    if (!n.is(syntax_kind::qualified_id) || !n.size() ||
        !n[0].is(syntax_kind::nested_name_specifier))
        return naming;
    size_t uses_before = name_uses.size();
    nominated_scope q;
    if (nested_name_specifier(n[0], false).into(q) ==
            analysis_result::well_formed &&
        !q.dependent && q.entity &&
        entity_table[q.entity].kind == entity_kind::class_type)
        naming = q.entity;
    name_uses.resize(uses_before);
    return naming;
}

/* the member e of a class a qualified-id names (at its token t): a pointer
   to member's operand, (*this)'s member, or the static member itself */
analysis_result semantic_analysis::class_member_value(SyntaxRef n,
                                                      token_index t,
                                                      entity_index e,
                                                      expression_meaning &m)
{
    complete_static_member_array(e);
    const entity &x = entity_table[e];
    if (x.kind == entity_kind::function && !x.details().next_overload) {
        VTRY(r, deleted_use(t, e));
    }
    if (contains_placeholder(x.type)) {
        VTRY(r, undeduced_use(t, e));
    }
    if (x.nonstatic_member && n == member_pointer_operand)
        return member_pointer_constant(t, e, m, qualified_naming_class(n));
    if (x.nonstatic_member)
        return implicit_member_access(t, e, m, qualified_naming_class(n));
    /* [impl.clang]: -fms-compatibility takes a dependent type name without
       typename */
    if (instantiation_depth && !tokens.files.behavior.microsoft_compatibility &&
        (x.kind == entity_kind::class_type ||
         x.kind == entity_kind::enumeration ||
         x.kind == entity_kind::typedef_name))
        return ill_formed_at_token(t,
                                   "a qualified-id naming a type is not an "
                                   "id-expression (a dependent type name "
                                   "needs typename)",
                                   "temp.res");
    if (x.kind != entity_kind::function && x.kind != entity_kind::variable)
        return not_supported_because(
            n, "expr.prim.id.qual",
            "a qualified-id naming neither a function nor a variable");
    /* [class.access]/4, as named_entity */
    if (!overload_set_called(t, e) && !accessible(e, using_naming_class(t)))
        return ill_formed_at_token(t,
                                   "a private or protected member's name can "
                                   "be used only by members and friends of "
                                   "the class in which it is declared",
                                   "class.access");
    /* [class.access.base]/5.3: a protected member named in class N is
       accessible "in a member or friend of class N, or in a member of a
       class P derived from N": not in a friend of P, unless P is the class
       the nested-name-specifier names (/5.4) */
    entity_index naming = {};
    if (x.access == Access::protected_ && !using_naming_class(t) &&
        !overload_set_called(t, e) && x.enclosing &&
        entity_table[x.enclosing].kind == entity_kind::class_type)
        naming = qualified_naming_class(n);
    if (naming && !accessible_named_in(naming, x.enclosing, x.access))
        return ill_formed_at_token(t,
                                   "a protected member named in a class is "
                                   "accessible only in a member or friend of "
                                   "that class or in a member of a class "
                                   "derived from it",
                                   "class.access.base");
    /* [basic.def.odr]/5: a reference usable in constant expressions is not
       odr-used: the name designates the entity it is bound to */
    if (x.details().constant_referent && !forced_odr_use)
        return named_entity(t, x.details().constant_referent, m);
    /* [expr.prim.id.qual]/2: "The result is the member ... The result is
       an lvalue if the member is a static member function or a data
       member" */
    m = expression_meaning();
    m.category = value_category::lvalue;
    m.type = x.type;
    m.entity = e;
    m.evaluation = constness::constant;
    const struct type record = type_table[x.type.unqualified()];
    if (record.kind == type_kind::lvalue_reference ||
        record.kind == type_kind::rvalue_reference) {
        /* [expr.type]/1: "If an expression initially has the type
           "reference to T", the type is adjusted to T prior to any further
           analysis." */
        m.type = record.operand;
        m.entity = 0;
        m.evaluation = constness::unknown;
    }
    m.node = expression_node(semantic_kind::entity, m, t, e.index());
    return analysis_result::well_formed;
}

} // namespace cplusplus
