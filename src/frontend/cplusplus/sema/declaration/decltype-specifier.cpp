/*
 * decltype-specifier.cpp: [dcl.type.decltype] Decltype specifiers: the type
 * a decltype-specifier denotes (/1).  The grammar is in decl-specifier.cpp.
 *
 * Not analysed: an operand naming a non-type template-parameter (/1's
 * second case, which has no rules yet), and
 * /2's prvalue of incomplete or abstract class type.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "common/span.h"

namespace cplusplus
{

/* whether operand is an unparenthesized id-expression or class member
   access ([dcl.type.decltype]/1's third case) */
bool semantic_analysis::names_entity(SyntaxElement operand) const
{
    if (operand.is_token())
        return operand.is_identifier();
    if (operand.is(syntax_kind::qualified_id))
        return true;
    /* (a function template-id, g<int>, is an id-expression as well) */
    if (operand.is(syntax_kind::simple_template_id))
        return true;
    if (!operand.is(syntax_kind::postfix_expression) || operand.size() != 3)
        return false;
    SyntaxElement op = operand[1];
    return op.is(preprocessing_op_or_punc::DOT,
                 preprocessing_op_or_punc::ARROW);
}

/*
 * [dcl.type.decltype]/1: "otherwise, if E is an unparenthesized
 * id-expression or an unparenthesized class member access, decltype(E) is
 * the type of the entity named by E. ... otherwise, if E is an xvalue,
 * decltype(E) is T&&, where T is the type of E; otherwise, if E is an
 * lvalue, decltype(E) is T&, where T is the type of E; otherwise,
 * decltype(E) is the type of E."
 */
bool semantic_analysis::decltype_of(const expression_meaning &m, bool named,
                                    qualified_type &type)
{
    if (named) {
        if (!m.node)
            return false;
        /* "if E is an unparenthesized id-expression naming a structured
           binding ([dcl.struct.bind]), decltype(E) is the referenced type
           as given in the specification of the structured binding
           declaration" */
        if (m.binding) {
            type = entity_table[m.binding].type;
            return true;
        }
        const semantic_node &n = semantics[m.node];
        if (n.kind == semantic_node::Kind::entity && n.a) {
            type = entity_table[n.entity_a()].type;
            /* a class template-parameter's name: its declared type, not
               its object's const one ([temp.param]/8) */
            if (entity_table[n.entity_a()].details().template_parameter_object)
                type = qualified_type::make(type.unqualified(), cv_none);
            return true;
        }
        if (n.kind == semantic_node::Kind::member && n.b) {
            type = entity_table[n.entity_b()].type;
            return true;
        }
        /* a function template-id (g<int>, one of a specialization): the
           type of the function it names, not a reference to it */
        if (type_table[m.type.unqualified()].kind == type::Kind::function &&
            m.category == value_category::lvalue) {
            type = m.type;
            return true;
        }
        /* an enumerator, or a non-type template parameter of a non-class
           type, whose argument replaced it ([temp.param]/6: a prvalue; a
           function's or member's address, a null pointer, a constant):
           the prvalue's type, which is the parameter's after any type
           deduction ([dcl.type.decltype]/1.3), the other id-expressions
           being lvalues */
        if (m.category == value_category::prvalue) {
            type = m.type;
            return true;
        }
        return false;
    }
    const struct type record = type_table[m.type.unqualified()];
    if (record.kind == type::Kind::none ||
        record.kind == type::Kind::placeholder ||
        record.kind == type::Kind::dependent)
        return false;
    type_index reference = 0;
    if (m.category == value_category::xvalue)
        reference = type_table.rvalue_reference_to(m.type);
    if (m.category == value_category::lvalue)
        reference = type_table.lvalue_reference_to(m.type);
    type = m.type;
    if (m.xvalue_lane) {
        /* [ext:gnu_vector_size] */
        reference = type_table.rvalue_reference_to(
            qualified_type::make(m.type.unqualified(), m.xvalue_lane_cv));
    }
    if (reference)
        type = qualified_type::make(reference, cv_none);
    return true;
}

/*
 * [dcl.type.decltype]:
 *
 *     decltype-specifier:
 *         decltype ( expression )
 *
 * "The operand of the decltype specifier is an unevaluated operand".
 */
analysis_result semantic_analysis::decltype_type(SyntaxRef n,
                                                 qualified_type &type)
{
    if (n.size() != 4)
        return not_supported_because(
            n, "dcl.type.decltype",
            "a decltype-specifier of an unexpected shape");
    SyntaxElement operand = n[2];
    /* [ext:clang_pack_indexing] an unparenthesized E...[I] is its element's
       unparenthesized id-expression (not a type-dependent one, below) */
    uint32_t element = 0;
    bool indexed = false;
    if (operand.is_node() &&
        operand.is(syntax_kind::clang_pack_index_expression)) {
        bool dependent = false;
        VTRY(r, pack_index(operand, element, dependent));
        if (!dependent) {
            indexed = true;
            operand = operand[0];
        }
    }
    expansion_scope scope(*this, indexed, element);
    if (operand.is_token() && operand.is_identifier()) {
        lookup_result found = lookup_unqualified(
            tokens.identifier(operand.token()), lookup_filter::any);
        entity_index named = found.entity;
        if (!named && !found.ambiguous)
            named = found.unknown_entity;
        if (named && entity_table[named].kind == entity::Kind::none &&
            !entity_table[named].held_by_template &&
            entity_table[named].type.unqualified() &&
            !contains_placeholder(entity_table[named].type) &&
            !depends_on_template_parameter(entity_table[named].type)) {
            type = entity_table[named].type;
            return analysis_result::well_formed;
        }
    }
    /* an operand that names a template parameter (or a type that depends
       on one) is type-dependent ([temp.dep.expr]): not analysed */
    if (!indexed && names_dependent_entity(n.first_token(), n.end_token())) {
        /* [temp.dep.expr]/4: "Expressions of the following forms are never
           type-dependent (because the type of the expression cannot be
           dependent): ... sizeof unary-expression, sizeof ( type-id ),
           sizeof ... ( identifier ), alignof ( type-id )": decltype of one
           is std::size_t, whatever the operand names (sizeof or alignof
           first) */
        SyntaxElement inner = operand;
        while (inner.is_node() && inner.size() == 1)
            inner = inner[0];
        /* ([temp.over.link]/5: in the template's own declaration it is
           the expression's decltype all the same, a distinct type the
           mangling spells as written, [abi:mangle.decltype]) */
        if (inner.is_node() && inner.is(syntax_kind::unary_expression) &&
            inner.size() > 1 &&
            (inner[0].is(standard_keyword::sizeof_) ||
             inner[0].is(standard_keyword::alignof_)) &&
            (instantiating || class_instantiating || substituting)) {
            type = qualified_type::make(
                type_table.fundamental(fundamental_type::unsigned_long_int),
                cv_none);
            return analysis_result::well_formed;
        }
        /* [temp.dep.type]/10.3: "denoted by decltype(expression), where
           expression is type-dependent" a dependent type, in a template's
           own declaration (an instantiation's names are bound to
           arguments) */
        if (instantiating || class_instantiating || substituting)
            return not_supported_because(n, "temp.dep.expr",
                                         "a type-dependent decltype operand "
                                         "while instantiating or substituting");
        type = qualified_type::make(dependent_written_type(n), cv_none);
        return analysis_result::well_formed;
    }
    expression_meaning m;
    unevaluated++;
    unevaluated_operator++;
    analysis_result r = with_value(atomic_object_operand, true,
                                   [&] { return expression(operand, m); });
    unevaluated_operator--;
    unevaluated--;
    if (r != analysis_result::well_formed)
        return r;
    if (m.bit_field_width && !names_entity(operand))
        return not_supported_because(
            n, "class.bit",
            "decltype of a bit-field expression that is no name");
    bool named = names_entity(operand);
    if (!decltype_of(m, named, type))
        return not_supported_because(
            n, "dcl.type.decltype",
            "an operand whose decltype cannot be determined");
    /* [ext:clang_vla] a variable length array type is the declaration's
       own: clang refuses it as a template argument and in the type traits */
    if (has_variable_bound(type))
        return not_supported_because(n, "dcl.array",
                                     "decltype of a variable length array");
    return analysis_result::well_formed;
}

/* whether one of the arguments a pack is bound to is a type that depends
   on a template parameter ([temp.dep.type]/10.3): an alias template used
   in another template's declaration */
bool semantic_analysis::pack_depends(entity_index pack) const
{
    for (uint32_t i = 0; i < entity_table[pack].member_count; i++) {
        entity_index a = pack_elements[entity_table[pack].value + i];
        if (a && entity_table[a].kind == entity::Kind::typedef_name &&
            depends_on_template_parameter(entity_table[a].type))
            return true;
    }
    return false;
}

/* whether a name in [first, end) denotes a template parameter, or a
   variable or type whose type depends on one ([temp.dep.expr]); a
   function template's type depends on its own parameters, not the
   call's: only parameters, packs, variables and type names count */
bool semantic_analysis::names_dependent_entity(token_index first,
                                               token_index end) const
{
    for (token_index t = first; t < end; t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        lookup_result found =
            lookup_unqualified(tokens.identifier(t), lookup_filter::any);
        entity_index e = found.entity;
        if (!e && !found.ambiguous && found.unknown_entity &&
            !entity_table[found.unknown_entity].held_by_template)
            e = found.unknown_entity;
        if (!e) {
            /* (lookup leaves a pack's name unknown outside a pattern) */
            entity_index pack = find_pack(tokens.identifier(t));
            if (pack && pack_depends(pack))
                return true;
            continue;
        }
        entity::Kind k = entity_table[e].kind;
        /* [temp.dep.constexpr]/2: a template parameter bound to a
           value-dependent argument (an alias template's, N = sizeof...(T))
           names that expression */
        if (k == entity::Kind::dependent_value)
            return true;
        /* (an instantiation's pointer or reference parameter is its
           argument, [temp.dep.expr]) */
        if (k == entity::Kind::none && entity_table[e].argument_bound &&
            address_parameter_type(entity_table[e].type) &&
            !depends_on_template_parameter(entity_table[e].type))
            continue;
        if ((k == entity::Kind::none &&
             (entity_table[e].template_record ||
              (entity_table[e].argument_bound &&
               depends_on_template_parameter(entity_table[e].type)))) ||
            is_template_template_parameter(e))
            return true;
        if ((k == entity::Kind::variable || k == entity::Kind::typedef_name) &&
            depends_on_template_parameter(entity_table[e].type))
            return true;
    }
    return false;
}

/* whether no name in x names a template parameter or a type that depends
   on one: x can be analysed where it is written */
bool semantic_analysis::names_nothing_dependent(SyntaxRef x)
{
    for (token_index t = x.first_token(); t < x.end_token(); t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        uint32_t id = tokens.identifier(t);
        entity_index e = lookup_unqualified(id, lookup_filter::any).entity;
        if (find_pack(id))
            return false;
        if (e && depends_on_template_parameter(entity_table[e].type))
            return false;
    }
    return true;
}

bool semantic_analysis::ends_in_ellipsis(SyntaxElement a) const
{
    return a.is_node() && is_operator(tokens[a.end_token() - 1],
                                      preprocessing_op_or_punc::ELLIPSIS);
}

/* a pack of values an instantiation bound (empty: any bound pack that
   does not depend, whose expansion is nothing either way) */
bool semantic_analysis::value_pack(entity_index pack) const
{
    for (uint32_t i = 0; i < entity_table[pack].member_count; i++) {
        entity_index a = pack_elements[entity_table[pack].value + i];
        if (!a || entity_table[a].kind != entity::Kind::enumerator)
            return false;
    }
    return true;
}

/* [impl.clang] a call of a function named by a qualified-id or an
   identifier (dragonbox's min_(-max_k, min_k)) none of whose
   operands depends on a template parameter (libc++'s
   std::get<_Idx>(__bound_args_) in a call wrapper's member): the
   specialization it calls, which clang names (L _Z <encoding> E); in an
   expansion over an index pack of the class, one for each element */
void semantic_analysis::collect_written_calls(
    SyntaxElement x, uint32_t element, owned_array<written_binding> &found)
{
    if (!x.is_node())
        return;
    if (x.is(syntax_kind::initializer_list)) {
        owned_array<SyntaxElement> items;
        for (auto item : x.items(syntax_kind::initializer_list))
            items.append(item);
        for (size_t i = 0; i < items.size(); i++) {
            if (items[i].is(preprocessing_op_or_punc::ELLIPSIS))
                continue;
            bool expanded = i + 1 < items.size() &&
                            items[i + 1].is(preprocessing_op_or_punc::ELLIPSIS);
            if (!expanded) {
                collect_written_calls(items[i], element, found);
                continue;
            }
            if (!items[i].is_node())
                continue;
            uint32_t count = 0;
            bool own = false;
            if (!expansion_count(items[i].first_token(), items[i].end_token(),
                                 count, own) ||
                own)
                continue;
            for (uint32_t k = 0; k < count; k++)
                collect_written_calls(items[i], k, found);
        }
        return;
    }
    if (x.is(syntax_kind::postfix_expression) &&
        (x.size() == 3 || x.size() == 4) &&
        (x[0].is(syntax_kind::qualified_id) || x[0].is_identifier() ||
         x[0].is(syntax_kind::simple_template_id)) &&
        x[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
        !names_dependent_entity(x.first_token(), x.end_token())) {
        size_t unsupported_before = unsupported.size();
        expression_meaning m;
        analysis_result r = analysis_result::well_formed;
        {
            expansion_scope expanding_pattern(*this, element != UINT32_MAX,
                                              element);
            unevaluated++;
            r = expression(x, m);
            unevaluated--;
        }
        unsupported.resize(unsupported_before);
        if (r == analysis_result::well_formed && m.node &&
            semantics[m.node].kind == semantic_node::Kind::call) {
            uint32_t callee = semantics[m.node].a;
            if (callee &&
                semantics[callee].kind == semantic_node::Kind::entity) {
                written_binding b;
                SyntaxRef whole = x;
                b.cast = whole.index().index();
                b.element = element;
                b.specialization = entity_index_in(semantics[callee].a);
                b.type = m.type;
                found.append(b);
            }
        }
    }
    for (SyntaxElement c : x.elements())
        collect_written_calls(c, element, found);
}

/* [impl.clang] a pack expansion among a template-id's written arguments whose pattern
   names a pack an enclosing instantiation bound (libc++'s
   _And<_IsDefault<_Tp>...> in tuple's constructors): the pattern's type for
   each element, which the mangler spells one after another as clang does
   (cast the type-id's node).  False when no such pack, or a type does not
   analyse */
bool semantic_analysis::collect_written_expansion(
    SyntaxElement a, owned_array<written_binding> &found)
{
    owned_array<entity_index> packs;
    for (token_index k = a.first_token(); k < a.end_token(); k++) {
        if (tokens[k].kind != token_kind::identifier)
            continue;
        entity_index pack = find_pack(tokens.identifier(k));
        if (!pack || pack_depends(pack))
            continue;
        bool seen = false;
        for (entity_index p : packs)
            seen = seen || p == pack;
        if (!seen)
            packs.append(pack);
    }
    if (packs.empty())
        return false;
    uint32_t count = entity_table[packs[0]].member_count;
    for (entity_index p : packs)
        if (entity_table[p].member_count != count)
            return false;
    if (!count)
        return false;
    owned_array<entity> saved;
    for (entity_index p : packs)
        saved.append(entity_table[p]);
    owned_array<written_binding> made;
    bool ok = true;
    for (uint32_t i = 0; i < count && ok; i++) {
        for (size_t k = 0; k < packs.size(); k++) {
            entity_index element = pack_elements[saved[k].value + i];
            ok = ok && element &&
                 entity_table[element].kind == entity::Kind::typedef_name;
            if (!ok)
                break;
            entity_table[packs[k]].kind = entity::Kind::typedef_name;
            entity_table[packs[k]].type = entity_table[element].type;
        }
        if (!ok)
            break;
        size_t unsupported_before = unsupported.size();
        qualified_type t;
        {
            expansion_scope expanding_pattern(*this, true, 0, true);
            ok = type_id(a).into(t) == analysis_result::well_formed;
        }
        unsupported.resize(unsupported_before);
        written_binding b;
        SyntaxRef ar = a;
        b.cast = ar.index().index();
        b.element = i;
        b.type = t;
        made.append(b);
    }
    for (size_t k = 0; k < packs.size(); k++)
        entity_table[packs[k]] = saved[k];
    if (!ok)
        return false;
    for (const written_binding &b : made)
        found.append(b);
    return true;
}

/* the types of the casts written in x, analysed with the alias template's
   names bound ([expr.cast]: ( type-id ) cast-expression); a type that does
   not analyse is left out (the mangler then has no encoding) */
/* the class template a simple-type-specifier with no template arguments
   names, C or N::C; none for another form */
entity_index semantic_analysis::placeholder_template_named(SyntaxElement x,
                                                           bool alias)
{
    lookup_result named;
    if (x.is_token()) {
        if (!x.is_identifier())
            return 0;
        named = lookup_unqualified(tokens.identifier(x.token()),
                                   lookup_filter::any);
    } else {
        if (!x.is(syntax_kind::simple_type_specifier) || x.size() != 2 ||
            !x[0].is(syntax_kind::nested_name_specifier) || !x[1].is_token() ||
            !x[1].is_identifier())
            return 0;
        nominated_scope scope;
        size_t unsupported_before = unsupported.size();
        analysis_result r = nested_name_specifier(x[0], false).into(scope);
        unsupported.resize(unsupported_before);
        if (r != analysis_result::well_formed || !scope.entity)
            return 0;
        named = lookup_qualified(scope.entity, tokens.identifier(x[1].token()),
                                 lookup_filter::any);
    }
    entity_index e = named.unknown_entity;
    if (!e)
        e = named.entity;
    template_ref ct = class_template_of(e);
    if (!ct && alias)
        ct = alias_template_of(e);
    if (named.ambiguous || !ct || (!alias && function_templates[ct].is_alias))
        return 0;
    /* (the template's name, not a specialization's) */
    const entity &k = entity_table[e];
    if (k.kind == entity::Kind::class_type && k.instantiation)
        return 0;
    return function_templates[ct].entity;
}

void semantic_analysis::collect_written_casts(
    SyntaxElement x, owned_array<written_binding> &found)
{
    if (!x.is_node())
        return;
    /* sizeof ( type-id ), alignof ( type-id ) and the named casts
       (static_cast < type-id > ( e )): the type-id's type, for the mangler
       (cast the type-id's node) */
    SyntaxElement operand_type_id;
    if (x.is(syntax_kind::unary_expression) && x.size() == 4 &&
        (x[0].is(standard_keyword::sizeof_) ||
         x[0].is(standard_keyword::alignof_)) &&
        x[2].is(syntax_kind::type_id))
        operand_type_id = x[2];
    if (x.is(syntax_kind::postfix_expression) && x.size() == 7 &&
        (x[0].is(standard_keyword::static_cast_) ||
         x[0].is(standard_keyword::dynamic_cast_) ||
         x[0].is(standard_keyword::const_cast_) ||
         x[0].is(standard_keyword::reinterpret_cast_)) &&
        x[2].is(syntax_kind::type_id))
        operand_type_id = x[2];
    if (operand_type_id) {
        size_t unsupported_before = unsupported.size();
        qualified_type t;
        analysis_result r = type_id(operand_type_id).into(t);
        unsupported.resize(unsupported_before);
        if (r == analysis_result::well_formed) {
            written_binding b;
            SyntaxRef ar = operand_type_id;
            b.cast = ar.index().index();
            b.type = t;
            found.append(b);
        }
    }
    /* f<A>() (std::declval<const T &>()): which specialization it calls,
       for a mangler that names it ([abi:expressions] L_Z) */
    if (x.is(syntax_kind::postfix_expression) && x.size() == 3 &&
        x[0].is(syntax_kind::simple_template_id) &&
        names_nothing_dependent(SyntaxRef(x[0])) &&
        x[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
        size_t unsupported_before = unsupported.size();
        expression_meaning m;
        unevaluated++;
        analysis_result r = expression(x, m);
        unevaluated--;
        unsupported.resize(unsupported_before);
        if (r == analysis_result::well_formed && m.node &&
            semantics[m.node].kind == semantic_node::Kind::call) {
            uint32_t callee = semantics[m.node].a;
            if (callee &&
                semantics[callee].kind == semantic_node::Kind::entity) {
                written_binding b;
                SyntaxRef named = x[0];
                b.cast = named.index().index();
                b.specialization = semantics[callee].entity_a();
                b.type = m.type;
                found.append(b);
            }
        }
    }
    /* S<A>{...}: the class it makes, for tl <type>; S<T>{} of a dependent
       specialization ([temp.dep.type]), the type the name denotes */
    if (x.is(syntax_kind::postfix_expression) && x.size() == 2 &&
        x[0].is(syntax_kind::simple_template_id,
                syntax_kind::simple_type_specifier) &&
        x[1].is(syntax_kind::braced_init_list)) {
        SyntaxRef named = x[0];
        bool dependent =
            !names_nothing_dependent(named) ||
            names_dependent_entity(named.first_token(), named.end_token());
        size_t unsupported_before = unsupported.size();
        qualified_type t;
        bool ok = false;
        if (!dependent) {
            expression_meaning m;
            unevaluated++;
            ok = expression(x, m) == analysis_result::well_formed;
            unevaluated--;
            t = m.type;
        } else if (x[1].size() == 2) {
            type_index q = 0;
            Qualifiers cv = cv_none;
            if (x[0].is(syntax_kind::simple_template_id))
                ok = template_type(x[0], 0, false, q) ==
                     analysis_result::well_formed;
            else
                ok = qualified_type_name(x[0], q, cv) ==
                     analysis_result::well_formed;
            ok = ok && q;
            t = qualified_type::make(q, cv);
        }
        unsupported.resize(unsupported_before);
        if (ok) {
            written_binding b;
            SyntaxRef whole = x;
            b.cast = whole.index().index();
            b.type = t;
            found.append(b);
        }
    }
    if (x.is(syntax_kind::cast_expression) && x.size() == 4 &&
        x[1].is(syntax_kind::type_id)) {
        size_t unsupported_before = unsupported.size();
        qualified_type t;
        analysis_result r = type_id(x[1]).into(t);
        unsupported.resize(unsupported_before);
        if (r == analysis_result::well_formed) {
            written_binding b;
            SyntaxRef r2 = x;
            b.cast = r2.index().index();
            b.type = t;
            found.append(b);
        }
    }
    /* T{}, T a class's name alone: its type, for the mangler (cast the
       postfix-expression's node).  Only the empty one of a class: other
       forms, mangled, would let redefinitions through that are not told
       apart yet */
    if (x.is(syntax_kind::postfix_expression) && x.size() == 2 &&
        x[0].is_identifier() && x[1].is(syntax_kind::braced_init_list) &&
        x[1].size() == 2) {
        lookup_result named = lookup_unqualified(
            tokens.identifier(x[0].token()), lookup_filter::any);
        entity_index e = named.entity;
        if (e && !named.ambiguous && !named.unknown &&
            entity_table[e].kind == entity::Kind::class_type) {
            written_binding b;
            SyntaxRef ar = x;
            b.cast = ar.index().index();
            b.type = entity_table[e].type;
            found.append(b);
        }
    }
    /* size_t{1}, a typedef-name of a fundamental type: that type, for
       tl <type> */
    if (x.is(syntax_kind::postfix_expression) && x.size() == 2 &&
        x[0].is_identifier() && x[1].is(syntax_kind::braced_init_list)) {
        entity_index e = lookup_unqualified(tokens.identifier(x[0].token()),
                                            lookup_filter::any)
                             .entity;
        if (e && entity_table[e].kind == entity::Kind::typedef_name &&
            type_table[entity_table[e].type.unqualified()].kind ==
                type::Kind::fundamental) {
            written_binding b;
            SyntaxRef ar = x;
            b.cast = ar.index().index();
            b.type = entity_table[e].type;
            found.append(b);
        }
    }
    /* C(e...) and N::C(e...), C a class template with no arguments: a
       placeholder for a deduced class type ([dcl.type.class.deduct]), which
       [abi:expressions] cv <type> names as the template */
    if (x.is(syntax_kind::postfix_expression) && x.size() >= 3 &&
        x[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
        if (entity_index ct = placeholder_template_named(x[0])) {
            written_binding b;
            SyntaxRef whole = x;
            b.cast = whole.index().index();
            b.placeholder = ct;
            found.append(b);
        }
    }
    /* N::C() and N::C(x), a class named by a qualified name: that class, for
       cv <type> (cast the simple-type-specifier's node) */
    if (x.is(syntax_kind::postfix_expression) && x.size() >= 3 &&
        x[0].is(syntax_kind::simple_type_specifier) &&
        x[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
        size_t unsupported_before = unsupported.size();
        type_index named = 0;
        Qualifiers named_cv = cv_none;
        analysis_result r = qualified_type_name(x[0], named, named_cv);
        unsupported.resize(unsupported_before);
        if (r == analysis_result::well_formed && named) {
            written_binding b;
            SyntaxRef ar = x[0];
            b.cast = ar.index().index();
            b.type = qualified_type::make(named, named_cv);
            found.append(b);
        }
    }
    /* N::A and C<args>::A as a template-argument, A a class or alias
       template ([temp.arg.template]): the template, for the mangler's
       <template-template-arg> (cast the type-id's node) */
    if (x.is(syntax_kind::type_id) && x.size() == 1 &&
        x[0].is(syntax_kind::type_specifier_seq) && x[0].size() == 1 &&
        x[0][0].is(syntax_kind::simple_type_specifier)) {
        if (entity_index ct = placeholder_template_named(x[0][0], true)) {
            written_binding b;
            SyntaxRef ar = x;
            b.cast = ar.index().index();
            b.placeholder = ct;
            found.append(b);
        }
    }
    /* Q<args>:: in a nested-name-specifier, Q a class template: its
       (dependent) specialization, for the mangler (cast the template-id's
       node) */
    if (x.is(syntax_kind::nested_name_specifier) && x.size() == 2 &&
        x[0].is(syntax_kind::simple_template_id)) {
        size_t unsupported_before = unsupported.size();
        type_index q = 0;
        analysis_result r = template_type(x[0], 0, false, q);
        unsupported.resize(unsupported_before);
        if (r == analysis_result::well_formed) {
            written_binding b;
            SyntaxRef ar = x[0];
            b.cast = ar.index().index();
            b.type = qualified_type::make(q, cv_none);
            found.append(b);
        }
    }
    /* ns::A<args>::, the template-id after namespaces (and before the
       names of its members, ns::A<args>::B::): the type it names, for the
       same */
    uint32_t template_at = 0;
    if (x.is(syntax_kind::nested_name_specifier) && x.size() % 2 == 0)
        for (uint32_t i = 2; i < x.size() && !template_at; i += 2)
            if (x[i].is(syntax_kind::simple_template_id))
                template_at = i;
    if (template_at && x[0].is_identifier()) {
        entity_index scope = lookup_unqualified(tokens.identifier(x[0].token()),
                                                lookup_filter::any)
                                 .entity;
        for (uint32_t i = 2; i < template_at && scope; i += 2)
            scope = entity_table.find(scope, tokens.identifier(x[i].token()));
        if (scope) {
            size_t unsupported_before = unsupported.size();
            type_index made = 0;
            analysis_result r =
                template_type(x[template_at], scope, true, made);
            unsupported.resize(unsupported_before);
            if (r == analysis_result::well_formed) {
                written_binding b;
                SyntaxRef ar = x[template_at];
                b.cast = ar.index().index();
                b.type = qualified_type::make(made, cv_none);
                found.append(b);
            }
        }
    }
    /* typename Q::template X<args> ([temp.dep.type]/9): the qualifier's
       type (element 0) and the type arguments, for the mangler */
    if (x.is(syntax_kind::typename_specifier) && x.size() >= 3 &&
        x[1].is(syntax_kind::nested_name_specifier) &&
        x[x.size() - 1].is(syntax_kind::simple_template_id)) {
        size_t before = found.size();
        size_t unsupported_before = unsupported.size();
        SyntaxRef r = x;
        nominated_scope scope;
        bool ok = nested_name_specifier(x[1], true).into(scope) ==
                      analysis_result::well_formed &&
                  scope.dependent;
        if (ok) {
            written_binding b;
            b.cast = r.index().index();
            b.element = 0;
            b.type = qualified_type::make(scope.dependent, cv_none);
            found.append(b);
            SyntaxElement id = x[x.size() - 1];
            uint32_t count = 0;
            /* the arguments, a pack expansion of a pack an alias
               template's instantiation bound (Rest...) one per element, as
               clang lists them */
            owned_array<SyntaxElement> written;
            owned_array<bool> expansion;
            for (uint32_t i = 2; i + 1 < id.size() && ok; i++) {
                if (id[i].is(syntax_kind::template_argument_list)) {
                    ok = expansion_list(id[i], written, expansion);
                } else if (id[i].is(preprocessing_op_or_punc::ELLIPSIS)) {
                    if (written.empty() || expansion.back())
                        ok = false;
                    else
                        expansion.back() = true;
                } else if (!id[i].is(preprocessing_op_or_punc::COMMA)) {
                    written.append(id[i]);
                    expansion.append(false);
                }
            }
            for (size_t w = 0; w < written.size() && ok; w++) {
                SyntaxElement a = written[w];
                bool expanded = expansion[w];
                /* (a non-type argument: the mangler spells it from what is
                   written, an expression) */
                if (!a.is(syntax_kind::type_id)) {
                    ok = !expanded;
                    continue;
                }
                if (a.is(syntax_kind::type_id) && a.size() == 2 &&
                    a[1].is(preprocessing_op_or_punc::ELLIPSIS))
                    expanded = true;
                uint32_t times = 1;
                if (expanded) {
                    token_index first = a.first_token();
                    token_index end = a.end_token();
                    if (end > first + 1 &&
                        SyntaxElement::from_token(end - 1).is(
                            preprocessing_op_or_punc::ELLIPSIS))
                        end--;
                    bool own = false;
                    ok = expansion_count(first, end, times, own) && !own;
                }
                for (uint32_t k = 0; k < times && ok; k++) {
                    qualified_type t;
                    {
                        expansion_scope expanding_scope(*this, expanded, k,
                                                        true);
                        ok = type_id(a).into(t) == analysis_result::well_formed;
                    }
                    if (ok) {
                        written_binding a2;
                        a2.cast = r.index().index();
                        a2.element = ++count;
                        a2.type = t;
                        found.append(a2);
                    }
                }
            }
        }
        unsupported.resize(unsupported_before);
        if (!ok)
            found.resize(before);
    }
    /* A<args>() and A<args>(e...), A a class or alias template: the type it
       names, for cv <type> (cast the template-id's node) */
    if (x.is(syntax_kind::postfix_expression) &&
        (x.size() == 3 || x.size() == 4) &&
        x[0].is(syntax_kind::simple_template_id) &&
        x[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
        x[x.size() - 1].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS) &&
        x[0][0].is_identifier()) {
        lookup_result named = lookup_unqualified(
            tokens.identifier(x[0][0].token()), lookup_filter::any);
        if (named.unknown_entity &&
            !names_function_template(named.unknown_entity)) {
            size_t unsupported_before = unsupported.size();
            type_index made = 0;
            analysis_result r = template_type(x[0], 0, false, made);
            unsupported.resize(unsupported_before);
            if (r == analysis_result::well_formed) {
                written_binding b;
                SyntaxRef id = x[0];
                b.cast = id.index().index();
                b.type = qualified_type::make(made, cv_none);
                found.append(b);
            }
        }
    }
    /* a template argument written as a type-id that is not a name
       (std::declval<_Iter&>()): its type, for the mangler (cast the
       type-id's node) */
    if (x.is(syntax_kind::simple_template_id) && x.size() >= 3) {
        owned_array<SyntaxElement> written;
        for (uint32_t i = 2; i + 1 < x.size(); i++) {
            if (x[i].is(syntax_kind::template_argument_list))
                for (SyntaxElement y : x[i].elements())
                    written.append(y);
            else
                written.append(x[i]);
        }
        for (SyntaxElement a : written) {
            if (!a.is(syntax_kind::type_id))
                continue;
            if (ends_in_ellipsis(a) && collect_written_expansion(a, found))
                continue;
            SyntaxElement inner = a;
            while (
                inner.is_node() && inner.size() == 1 &&
                inner.is(syntax_kind::type_id, syntax_kind::type_specifier_seq))
                inner = inner[0];
            /* (a keyword or a name: a class's, which the mangler cannot
               look up where the signature is written) */
            if (inner.is_token() && !inner.is_identifier() &&
                inner.keyword() == standard_keyword::none)
                continue;
            size_t unsupported_before = unsupported.size();
            qualified_type t;
            analysis_result r = type_id(a).into(t);
            unsupported.resize(unsupported_before);
            if (r != analysis_result::well_formed)
                continue;
            written_binding b;
            SyntaxRef ar = a;
            b.cast = ar.index().index();
            b.type = t;
            found.append(b);
        }
    }
    for (SyntaxElement c : x.elements())
        collect_written_casts(c, found);
}

/* [temp.dep.type]/10.3: the names in n that an alias template's
   instantiation bound to a type that depends on a template parameter (an
   alias template used in another template's declaration), or to a pack of
   such types */
void semantic_analysis::collect_written_bindings(
    SyntaxRef n, owned_array<written_binding> &found, bool every_name)
{
    /* a pack expansion's pattern written as a type-id (tuple<_Tp&&...>):
       the pack expansion of its type, the pack's name standing for the
       pack's type (the mangler's Dp <type>, a substitution candidate; cast
       the type-id's node) */
    if (n.is(syntax_kind::type_id)) {
        size_t unsupported_before = unsupported.size();
        qualified_type t;
        /* [impl.clang] a pack of an enclosing instantiation, expanded with
           one of the template's own: it stands for itself in the pattern,
           which clang mangles _SUBSTPACK_ */
        owned_array<entity_index> packs;
        owned_array<entity> saved;
        for (token_index k = n.first_token(); k < n.end_token(); k++) {
            if (tokens[k].kind != token_kind::identifier)
                continue;
            entity_index pack = find_pack(tokens.identifier(k));
            if (!pack || pack_depends(pack))
                continue;
            if (!substituted_pack_type) {
                entity_index e =
                    entity_table.make(entity::Kind::typedef_name, 0, 0);
                substituted_pack_type =
                    type_table.of_entity(type::Kind::template_parameter, e);
            }
            packs.append(pack);
            saved.append(entity_table[pack]);
            entity_table[pack].kind = entity::Kind::typedef_name;
            entity_table[pack].type =
                qualified_type::make(substituted_pack_type, cv_none);
        }
        analysis_result r = analysis_result::well_formed;
        {
            bool ellipsis = is_operator(tokens[n.end_token() - 1],
                                        preprocessing_op_or_punc::ELLIPSIS);
            expansion_scope expanding_pattern(*this, !packs.empty() || ellipsis,
                                              0, true);
            r = type_id(n).into(t);
        }
        for (size_t k = packs.size(); k-- > 0;)
            entity_table[packs[k]] = saved[k];
        unsupported.resize(unsupported_before);
        if (r == analysis_result::well_formed) {
            written_binding b;
            b.cast = n.index().index();
            b.type =
                qualified_type::make(type_table.pack_expansion_of(t), cv_none);
            found.append(b);
        }
    }
    collect_written_casts(n, found);
    collect_written_calls(n, UINT32_MAX, found);
    for (token_index t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        uint32_t id = tokens.identifier(t);
        bool seen = false;
        for (const written_binding &b : found)
            seen = seen || b.identifier == id;
        if (seen)
            continue;
        lookup_result x = lookup_unqualified(id, lookup_filter::any);
        entity_index e = x.entity;
        /* a non-type parameter an alias template bound to a value-dependent
           argument, which mangling spells in its place */
        entity_index value = e;
        if (!value)
            value = x.unknown_entity;
        if (value &&
            entity_table[value].kind == entity::Kind::dependent_value) {
            written_binding b;
            b.identifier = id;
            b.specialization = value;
            found.append(b);
            continue;
        }
        /* a non-type parameter an alias template bound to a value
           (enumerator_value's), which mangling spells as its value
           ([impl.clang] Impl<N + 1> of N = 3: plLi3ELi1E) */
        if (e && entity_table[e].kind == entity::Kind::enumerator &&
            entity_table[e].argument_bound) {
            written_binding b;
            b.identifier = id;
            b.type = entity_table[e].type;
            b.specialization = e;
            found.append(b);
            continue;
        }
        if (e) {
            /* (a template parameter's own name is no binding) */
            const struct type &r =
                type_table[entity_table[e].type.unqualified()];
            bool own = r.kind == type::Kind::template_parameter &&
                       entity_table[r.entity].name == id &&
                       !entity_table[e].type.cv();
            if (entity_table[e].kind == entity::Kind::typedef_name &&
                (every_name || (!own && depends_on_template_parameter(
                                            entity_table[e].type)))) {
                written_binding b;
                b.identifier = id;
                b.type = entity_table[e].type;
                found.append(b);
            }
            continue;
        }
        /* an instantiation's pointer or reference parameter: the object
           its argument names, which the mangler spells
           (specialization) */
        if (x.unknown_entity) {
            const entity &u = entity_table[x.unknown_entity];
            if (u.kind == entity::Kind::none && u.argument_bound && u.value &&
                address_parameter_type(u.type)) {
                written_binding b;
                b.identifier = id;
                b.type = u.type;
                b.specialization = entity_index_in(u.value);
                found.append(b);
                continue;
            }
        }
        entity_index pack = find_pack(id);
        /* [impl.clang] a class template's index pack: each element's value,
           which the mangler expands */
        if (pack && value_pack(pack)) {
            for (uint32_t i = 0; i < entity_table[pack].member_count; i++) {
                written_binding b;
                b.identifier = id;
                b.element = i;
                b.pack_position = entity_table[pack].first_member;
                b.specialization = pack_elements[entity_table[pack].value + i];
                b.type = entity_table[b.specialization].type;
                found.append(b);
            }
            if (!entity_table[pack].member_count) {
                written_binding b;
                b.identifier = id;
                b.element = UINT32_MAX - 1;
                b.pack_position = entity_table[pack].first_member;
                b.specialization = pack;
                found.append(b);
            }
            continue;
        }
        /* (sizeof...(P) is mangled by P's position whatever P is; P...[I]
           names the pack whatever its elements are) */
        bool indexed =
            t.index() + 2 < n.end_token().index() &&
            tokens[t + 1].kind == token_kind::operator_or_punctuator &&
            is_operator(tokens[t + 1], preprocessing_op_or_punc::ELLIPSIS) &&
            tokens[t + 2].kind == token_kind::operator_or_punctuator &&
            is_operator(tokens[t + 2], preprocessing_op_or_punc::LEFT_BRACKET);
        bool measured =
            t.index() >= 2 &&
            tokens[t - 2].kind == token_kind::operator_or_punctuator &&
            is_operator(tokens[t - 2], preprocessing_op_or_punc::ELLIPSIS);
        if (!pack || (!pack_depends(pack) && !measured && !indexed))
            continue;
        for (uint32_t i = 0; i < entity_table[pack].member_count; i++) {
            entity_index a = pack_elements[entity_table[pack].value + i];
            written_binding b;
            b.identifier = id;
            b.element = i;
            b.pack_position = entity_table[pack].first_member;
            if (a)
                b.type = entity_table[a].type;
            found.append(b);
        }
        if (!entity_table[pack].member_count) {
            /* (an empty pack: its name and position alone) */
            written_binding b;
            b.identifier = id;
            b.element = UINT32_MAX - 1;
            b.pack_position = entity_table[pack].first_member;
            found.append(b);
        }
    }
}

/* the dependent type of decltype-specifier n: one for the operands of the
   same tokens and the same bindings of its names */
type_index semantic_analysis::dependent_written_type(
    SyntaxRef n, bool every_name,
    optional<const owned_array<written_binding> &> also)
{
    owned_array<written_binding> bindings;
    collect_written_bindings(n, bindings, every_name);
    if (also)
        for (const written_binding &b : also.value())
            bindings.append(b);
    /* (chained by a hash of the operand's length and its bindings) */
    auto mix = [](uint64_t h, uint64_t v) {
        h = (h ^ v) * 0x9E3779B97F4A7C15u;
        return h ^ (h >> 29);
    };
    auto hashed = [&](uint64_t length, const written_binding *b,
                      uint32_t count) {
        uint64_t h = mix(length, count);
        for (auto &binding : common::vspan(b, count)) {
            h = mix(h, static_cast<uint64_t>(binding.identifier) << 32 |
                           binding.type.bits);
            h = mix(h, static_cast<uint64_t>(binding.element) << 32 |
                           binding.pack_position);
            h = mix(h, binding.placeholder.index());
        }
        return static_cast<size_t>(h >> 48);
    };
    written_types_by_key.update(dependent_written_types, [&](entity_index e) {
        auto y =
            SyntaxRef(node_index(static_cast<uint32_t>(entity_table[e].value)));
        return hashed(y.end_token() - y.first_token(),
                      written_bindings.data() + entity_table[e].first_member,
                      entity_table[e].member_count);
    });
    for (uint32_t k = written_types_by_key.first(
             hashed(n.end_token() - n.first_token(), bindings.data(),
                    static_cast<uint32_t>(bindings.size())));
         k; k = written_types_by_key.after(k)) {
        entity_index e = dependent_written_types[k - 1];
        auto y =
            SyntaxRef(node_index(static_cast<uint32_t>(entity_table[e].value)));
        bool same =
            y.end_token() - y.first_token() == n.end_token() - n.first_token();
        for (uint32_t i = 0; same && i < n.end_token() - n.first_token(); i++)
            same =
                same_token_spelling(n.first_token() + i, y.first_token() + i);
        same = same && entity_table[e].member_count == bindings.size();
        /* a binding's node (cast) is the other declaration's own: the
           same node is the one at the same tokens of the operand */
        auto same_node = [&](uint32_t x, uint32_t z) {
            if (!x || !z)
                return x == z;
            SyntaxRef a = SyntaxRef(node_index(x)),
                      b = SyntaxRef(node_index(z));
            return a.first_token() - y.first_token() ==
                       b.first_token() - n.first_token() &&
                   a.end_token() - y.first_token() ==
                       b.end_token() - n.first_token() &&
                   a.kind() == b.kind();
        };
        for (uint32_t i = 0; same && i < bindings.size(); i++) {
            const written_binding &a =
                written_bindings[entity_table[e].first_member + i];
            same = a.identifier == bindings[i].identifier &&
                   same_node(a.cast, bindings[i].cast) &&
                   a.pack_position == bindings[i].pack_position &&
                   a.element == bindings[i].element &&
                   a.specialization == bindings[i].specialization &&
                   a.placeholder == bindings[i].placeholder &&
                   a.type == bindings[i].type;
        }
        if (same)
            return entity_table[e].type.unqualified();
    }
    entity_index e = entity_table.make(entity::Kind::dependent_written, 0, 0);
    entity_table[e].value = n.index().index();
    entity_table[e].first_member =
        static_cast<uint32_t>(written_bindings.size());
    entity_table[e].member_count = static_cast<uint32_t>(bindings.size());
    for (const written_binding &b : bindings)
        written_bindings.append(b);
    entity_table[e].type = qualified_type::make(
        type_table.of_entity(type::Kind::dependent, e), cv_none);
    dependent_written_types.append(e);
    return entity_table[e].type.unqualified();
}

} // namespace cplusplus
