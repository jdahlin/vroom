/*
 * variadic-template.cpp: [temp.variadic] Variadic templates.
 *
 * [temp.variadic]/1: "A template parameter pack is a template parameter
 * that accepts zero or more template arguments."  /2: "A function
 * parameter pack is a function parameter that accepts zero or more function
 * arguments."  /5: "A pack expansion consists of a pattern and an ellipsis,
 * the instantiation of which produces zero or more instantiations of the
 * pattern in a list".
 *
 * A function template's template parameter pack (its last parameter) is
 * deduced from a call's trailing arguments (deduce_from_call) as one
 * template argument of kind pack, whose elements are pack_arguments'.  An
 * instantiation binds the pack's name to an entity of kind pack whose
 * elements are the arguments' typedef-names; the function parameter pack
 * of its declarator becomes one parameter per element (function,
 * parameter-declaration-clause.cpp), whose names the body finds as a pack of
 * their variables.  A pattern is analysed once per element with expanding set:
 * a name that finds a pack then finds its element expansion_element
 * (declared_in); a pack named outside a pattern is not known.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "common/span.h"

namespace cplusplus
{

token_index semantic_analysis::template_parameter_id(SyntaxRef p) const
{
    template_parameter_parts x;
    template_parameter_form(p, x);
    return x.id;
}

/* type-parameter: type-parameter-key ..._opt identifier_opt (= type-id)_opt
   or template-head type-parameter-key ..._opt identifier_opt (=
   id-expression)_opt; parameter-declaration: decl-specifier-seq,
   identifier or declarator_opt, (= initializer-clause)_opt */
bool semantic_analysis::template_parameter_form(
    SyntaxRef p, template_parameter_parts &out) const
{
    out = template_parameter_parts();
    if (!p.size())
        return false;
    /* [dcl.fct]/22: a parameter's decl-specifier-seq with a generic
       parameter type placeholder: an invented type template-parameter,
       its type-constraint the placeholder's (abbreviated_parameters) */
    if (p.is(syntax_kind::decl_specifier_seq)) {
        out.type = true;
        out.pack = invented_pack(p);
        for (auto child : p.elements())
            if (child.is(syntax_kind::placeholder_type_specifier) &&
                child[0].is(syntax_kind::type_constraint))
                out.constraint = child[0].index();
        return true;
    }
    /* OPTIMIZATION: each parameter's form once */
    owned_array<TemplateParameterForm> &forms = template_parameter_forms;
    if (2 * (template_parameter_forms_used + 1) > forms.size()) {
        owned_array<TemplateParameterForm> old;
        for (const TemplateParameterForm &f : forms)
            if (f.node)
                old.append(f);
        size_t grown = 256;
        if (forms.size())
            grown = 2 * forms.size();
        forms.resize(grown);
        for (TemplateParameterForm &f : forms)
            f = TemplateParameterForm();
        for (const TemplateParameterForm &f : old) {
            size_t i = (f.node * 0x9E3779B1u) & (grown - 1);
            while (forms[i].node)
                i = (i + 1) & (grown - 1);
            forms[i] = f;
        }
    }
    uint32_t node = p.index().index() + 1;
    size_t mask = forms.size() - 1;
    size_t i = (node * 0x9E3779B1u) & mask;
    while (forms[i].node && forms[i].node != node)
        i = (i + 1) & mask;
    if (!forms[i].node) {
        forms[i].node = node;
        forms[i].well_formed = template_parameter_form_of(p, forms[i].parts);
        template_parameter_forms_used++;
    }
    out = forms[i].parts;
    return forms[i].well_formed;
}

/* template_parameter_form of a type-parameter or a parameter-declaration */
bool semantic_analysis::template_parameter_form_of(
    SyntaxRef p, template_parameter_parts &out) const
{
    out = template_parameter_parts();
    uint32_t k = 1;
    out.type = p.is(syntax_kind::type_parameter);
    if (out.type) {
        if (p[0].is(syntax_kind::type_constraint)) {
            out.constraint = p[0].index();
        } else if (!p[0].is_token()) {
            if (!p[0].is(syntax_kind::template_head) || p.size() < 2 ||
                !p[1].is_token())
                return false;
            out.template_template = true;
            out.head = p[0].index();
            k = 2;
        }
    } else if (!p[0].is(syntax_kind::decl_specifier_seq)) {
        return false;
    }
    if (k < p.size() && p[k].is(preprocessing_op_or_punc::ELLIPSIS)) {
        out.pack = true;
        k++;
    }
    if (k < p.size() && p[k].is_token() && p[k].is_identifier()) {
        out.named = true;
        out.id = p[k].token();
        k++;
    } else if (!out.type && !out.pack && k < p.size() &&
               p[k].is(syntax_kind::noptr_declarator) && p[k].size() == 2 &&
               p[k][0].is(preprocessing_op_or_punc::ELLIPSIS) &&
               p[k][1].is_token() && p[k][1].is_identifier()) {
        /* [temp.param]/17: a non-type template parameter pack, int... N
           (the parser's declarator: the ellipsis, then the name) */
        out.pack = true;
        out.named = true;
        out.id = p[k][1].token();
        k++;
    } else if (!out.type && k < p.size() && !p[k].is_token()) {
        out.has_declarator = true;
        out.declarator = p[k];
        /* [temp.param]/17, [dcl.fct]/21: the pack is the "..." before the
           declarator-id, or where it would be, within any ptr-operators
           and parentheses (int&... R, int (*...F)(int)) */
        out.pack = out.pack || DeclaratorParts(p[k]).ellipsis;
        out.id = declarator_id(p[k]);
        out.named = out.id != 0;
        k++;
    }
    if (k + 2 == p.size() && p[k].is(preprocessing_op_or_punc::EQUAL)) {
        out.has_default = true;
        out.default_argument = p[k + 1];
        k += 2;
    }
    return k == p.size();
}

bool semantic_analysis::template_head_list(
    SyntaxRef head, owned_array<SyntaxRef> &parameters) const
{
    for (SyntaxElement c : head.elements()) {
        if (c.is_token())
            continue;
        if (c.is(syntax_kind::type_parameter,
                 syntax_kind::parameter_declaration)) {
            parameters.append(c);
            continue;
        }
        /* (its requires-clause: head_constraint) */
        if (c.is(syntax_kind::requires_clause))
            continue;
        if (!c.is(syntax_kind::template_parameter_list))
            return false;
        for (SyntaxElement p : c.elements()) {
            if (p.is_token())
                continue;
            if (!p.is(syntax_kind::type_parameter,
                      syntax_kind::parameter_declaration))
                return false;
            parameters.append(p);
        }
    }
    return true;
}

bool semantic_analysis::template_template_parameter(entity_index e) const
{
    const entity &x = entity_table[e];
    return x.kind == entity::Kind::template_entity && x.template_record &&
           function_templates[x.template_record].is_parameter;
}

/* [temp.param]/18: "If a template-parameter is a type-parameter with an
   ellipsis prior to its optional identifier ... the template-parameter is
   a template parameter pack" */
bool semantic_analysis::template_parameter_is_pack(uint32_t i) const
{
    template_parameter_parts x;
    return template_parameter_form(template_parameter_nodes[i], x) && x.pack;
}

semantic_analysis::template_parameter_form_kind
semantic_analysis::template_parameter_kind(entity_index t, uint32_t i,
                                           bool &pack,
                                           qualified_type &value_type) const
{
    uint32_t index =
        function_templates[entity_table[t].template_record].first_parameter + i;
    pack = template_parameter_is_pack(index);
    entity_index e = template_parameter_entities[index];
    value_type = qualified_type();
    if (entity_table[e].kind == entity::Kind::typedef_name)
        return template_parameter_form_kind::type;
    if (entity_table[e].kind == entity::Kind::template_entity)
        return template_parameter_form_kind::template_;
    value_type = entity_table[e].type;
    return template_parameter_form_kind::value;
}

bool semantic_analysis::template_argument_declaration(
    entity_index t, uint32_t i, entity_index named,
    entity_index &declared) const
{
    declared = 0;
    entity_index parameter = template_parameter_entities
        [function_templates[entity_table[t].template_record].first_parameter +
         i];
    const entity &p = entity_table[parameter];
    const entity &a = entity_table[named];
    if (p.kind != entity::Kind::template_entity || !p.template_record ||
        a.kind != entity::Kind::template_entity || !a.template_record)
        return false;
    uint32_t count = template_parameter_count(parameter);
    bool same = count == template_parameter_count(named);
    bool types_only = true;
    for (uint32_t k = 0; k < count; k++) {
        bool pack = false;
        qualified_type value_type;
        template_parameter_form_kind kind =
            template_parameter_kind(parameter, k, pack, value_type);
        types_only = types_only && kind == template_parameter_form_kind::type;
        if (!same || k >= template_parameter_count(named))
            continue;
        bool other_pack = false;
        qualified_type other_type;
        template_parameter_form_kind other =
            template_parameter_kind(named, k, other_pack, other_type);
        same = kind == other && pack == other_pack &&
               (kind == template_parameter_form_kind::type ||
                (kind == template_parameter_form_kind::value &&
                 value_type == other_type));
    }
    if (same)
        return true;
    if (!types_only)
        return false;
    declared = parameter;
    return true;
}

/* whether t is the name of a template parameter pack */
bool semantic_analysis::names_template_parameter_pack(qualified_type t) const
{
    const struct type &r = type_table[t.unqualified()];
    if (r.kind == type::Kind::lvalue_reference ||
        r.kind == type::Kind::rvalue_reference ||
        r.kind == type::Kind::pointer || r.kind == type::Kind::array)
        return names_template_parameter_pack(r.operand);
    /* ([temp.variadic]/5: node<T>'s T, not expanded within it) */
    if (r.kind == type::Kind::dependent && r.entity &&
        entity_table[r.entity].kind == entity::Kind::template_specialization &&
        entity_table[r.entity].instantiation) {
        const instantiation_record &x =
            instantiations[entity_table[r.entity].instantiation];
        for (uint32_t i = 0; i < x.argument_count; i++) {
            const template_argument &a =
                template_arguments[x.first_argument + i];
            if (a.kind == template_argument::kind_t::type &&
                !a.template_entity && names_template_parameter_pack(a.type))
                return true;
        }
        return false;
    }
    if (r.kind != type::Kind::template_parameter)
        return false;
    /* the first slot holding it */
    uint32_t found = 0;
    for (uint32_t k = first_parameter_slot(r.entity); k;
         k = parameter_slot_next[k - 1])
        if (!found || k < found)
            found = k;
    return found && template_parameter_is_pack(found - 1);
}

/* a pack's argument: its elements stored once, so that two packs of the
   same elements are the same argument (an instantiation's key) */
semantic_analysis::template_argument
semantic_analysis::make_pack(checked_span<const template_argument> elements)
{
    uint32_t count = static_cast<uint32_t>(elements.size());
    template_argument a;
    a.kind = template_argument::kind_t::pack;
    a.count = count;
    if (!count)
        return a;
    canonical_packs_by_key.update(
        canonical_packs, [&](const template_argument &p) {
            return instantiation_bucket(0, pack_arguments.data() + p.value,
                                        p.count);
        });
    for (uint32_t k = canonical_packs_by_key.first(
             instantiation_bucket(0, elements.data(), count));
         k; k = canonical_packs_by_key.after(k)) {
        const template_argument &prior = canonical_packs[k - 1];
        if (prior.count != count)
            continue;
        bool same = true;
        for (uint32_t i = 0; i < count && same; i++)
            same = pack_arguments[prior.value + i] == elements[i];
        if (same)
            return prior;
    }
    a.value = pack_arguments.size();
    for (auto &element : elements)
        pack_arguments.append(element);
    canonical_packs.append(a);
    return a;
}

entity_index
semantic_analysis::make_bound_pack(entity_index scope, uint32_t name,
                                   checked_span<const entity_index> elements)
{
    uint32_t count = static_cast<uint32_t>(elements.size());
    entity_index e = entity_table.make(entity::Kind::pack, name, scope);
    entity_table[e].value = pack_elements.size();
    entity_table[e].member_count = count;
    entity_table[e].defined = true;
    /* (its elements are an instantiation's arguments) */
    entity_table[e].argument_bound = true;
    for (entity_index element : elements)
        pack_elements.append(element);
    entity_table.bind(scope, name, e);
    return e;
}

entity_index semantic_analysis::find_pack(uint32_t name) const
{
    /* (as lookup_unqualified: a member-specification's names first) */
    entity_index start = current_scope;
    if (is_namespace(start) && defining_class)
        start = defining_class;
    /* (a member class template's specialization, defined in its enclosing
       class's scope: the specialization's own scope holds its parameters'
       packs, as lookup_unqualified) */
    for (entity_index s = defining_class; s && !is_namespace(start);
         s = entity_table[s].enclosing)
        if (entity_table[s].enclosing == start) {
            start = defining_class;
            break;
        }
    for (entity_index s = start;; s = entity_table[s].enclosing) {
        entity_index e = entity_table.find(s, name);
        if (e) {
            if (entity_table[e].kind != entity::Kind::pack)
                return 0;
            if (entity_table[e].argument_bound)
                argument_named = true;
            return e;
        }
        if (!s)
            return 0;
    }
}

static bool token_is(token_stream &tokens, token_index t,
                     preprocessing_op_or_punc op)
{
    return is_operator(tokens[t], op);
}

static bool token_opens(token_stream &tokens, token_index t)
{
    return token_is(tokens, t, preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
           token_is(tokens, t, preprocessing_op_or_punc::LEFT_BRACKET) ||
           token_is(tokens, t, preprocessing_op_or_punc::LEFT_BRACE);
}

static bool token_closes(token_stream &tokens, token_index t)
{
    return token_is(tokens, t, preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
           token_is(tokens, t, preprocessing_op_or_punc::RIGHT_BRACKET) ||
           token_is(tokens, t, preprocessing_op_or_punc::RIGHT_BRACE);
}

/* [temp.variadic]/5: the pattern of the pack expansion whose ellipsis is at
   `ellipsis`, within [first, ellipsis): back to the comma or opening
   bracket that begins its list element (g<A, Ts>(xs)...: the angle
   brackets of a template-argument-list are its own) */
static token_index inner_pattern_start(token_stream &tokens, token_index first,
                                       token_index ellipsis)
{
    uint32_t depth = 0, angles = 0;
    for (token_index t = ellipsis; t > first; t--) {
        token_index p = t - 1;
        if (token_closes(tokens, p)) {
            depth++;
            continue;
        }
        if (token_opens(tokens, p)) {
            if (!depth)
                return t;
            depth--;
            continue;
        }
        if (depth)
            continue;
        if (token_is(tokens, p, preprocessing_op_or_punc::GREATER))
            angles++;
        else if (token_is(tokens, p, preprocessing_op_or_punc::GREATER_GREATER))
            angles += 2;
        else if (token_is(tokens, p, preprocessing_op_or_punc::LESS)) {
            if (!angles)
                return t;
            angles--;
        } else if (token_is(tokens, p, preprocessing_op_or_punc::COMMA) &&
                   !angles)
            return t;
    }
    return first;
}

/* [temp.variadic]/7: "All of the packs expanded by a pack expansion shall
   have the same number of arguments specified." */
bool semantic_analysis::expansion_count(token_index first, token_index end,
                                        uint32_t &count,
                                        optional<bool &> own) const
{
    bool found = false;
    count = 0;
    /* [temp.variadic]/5: the packs of an inner pack expansion whose pattern
       is more than a name (f(g<Ts>(xs)...)...) are its own: [from, to] */
    owned_array<token_index> inner;
    for (token_index t = first; t < end; t++) {
        if (!token_is(tokens, t, preprocessing_op_or_punc::ELLIPSIS))
            continue;
        /* (a declarator's T ...A, sizeof...(Ts), a fold-expression's
           operator ...: not such an expansion) */
        if (t == first ||
            (t + 1 < end && tokens[t + 1].kind == token_kind::identifier))
            return false;
        token_index before = t - 1;
        /* [expr.sizeof]/5: sizeof...(Ts) names Ts, expands none */
        if (syntax_parser.keyword_of(tokens[before]) ==
            standard_keyword::sizeof_) {
            token_index close = t + 1;
            while (close < end &&
                   !token_is(tokens, close,
                             preprocessing_op_or_punc::RIGHT_PARENTHESIS))
                close++;
            inner.append(before);
            inner.append(close);
            continue;
        }
        if (!token_closes(tokens, before) &&
            tokens[before].kind != token_kind::identifier &&
            !token_is(tokens, before, preprocessing_op_or_punc::GREATER))
            return false;
        if (tokens[before].kind == token_kind::identifier &&
            syntax_parser.keyword_of(tokens[before]) != standard_keyword::none)
            return false;
        inner.append(inner_pattern_start(tokens, first, t));
        inner.append(t);
    }
    for (token_index t = first; t < end; t++) {
        bool in_inner = false;
        for (size_t i = 0; i < inner.size(); i += 2)
            if (t >= inner[i] && t <= inner[i + 1])
                in_inner = true;
        if (in_inner)
            continue;
        if (tokens[t].kind != token_kind::identifier)
            continue;
        /* (a member's name after . -> or ::) */
        if (t > first &&
            (token_is(tokens, t - 1, preprocessing_op_or_punc::DOT) ||
             token_is(tokens, t - 1, preprocessing_op_or_punc::ARROW) ||
             token_is(tokens, t - 1, preprocessing_op_or_punc::COLON_COLON)))
            continue;
        entity_index e = find_pack(tokens.identifier(t));
        if (!e) {
            if (own && own_pack_parameter(tokens.identifier(t)))
                own.value() = true;
            continue;
        }
        uint32_t n = entity_table[e].member_count;
        if (found && n != count)
            return false;
        count = n;
        found = true;
    }
    return found;
}

analysis_result semantic_analysis::parameter_pack_expansion(
    SyntaxRef d, bool last, uint32_t &elements, token_index &ellipsis)
{
    elements = 0;
    ellipsis = 0;
    token_index first = d.first_token(), end = d.end_token();
    /* [dcl.fct]/21: the ellipsis of a function parameter pack is the
       declarator's; one in the decl-specifier-seq is a template
       argument's (tuple<Ts...>&) */
    token_index from = first;
    if (d.size() && d[0].is(syntax_kind::decl_specifier_seq))
        from = d[0].end_token();
    /* an ellipsis in a function type's parameter list (R f(Args...)) is
       that type's, not the declarator's */
    owned_array<token_index> nested;
    owned_array<SyntaxElement> work;
    for (auto child : d.elements())
        work.append(child);
    while (!work.empty()) {
        SyntaxElement x = work.back();
        work.resize(work.size() - 1);
        if (x.is_token())
            continue;
        if (x.is(syntax_kind::parameters_and_qualifiers)) {
            nested.append(x.first_token());
            nested.append(x.end_token());
            continue;
        }
        for (auto child : x.elements())
            work.append(child);
    }
    auto in_nested = [&](token_index t) {
        for (size_t i = 0; i < nested.size(); i += 2)
            if (t >= nested[i] && t < nested[i + 1])
                return true;
        return false;
    };
    token_index found = 0;
    uint32_t ellipses = 0;
    for (token_index t = from; t < end; t++)
        /* ([expr.sizeof]/5: sizeof... (Ts) is no declarator's ellipsis) */
        if (token_is(tokens, t, preprocessing_op_or_punc::ELLIPSIS) &&
            !in_nested(t) &&
            !(t > first && syntax_parser.keyword_of(tokens[t - 1]) ==
                               standard_keyword::sizeof_)) {
            found = t;
            ellipses++;
        }
    if (ellipses != 1)
        return analysis_result::well_formed;
    uint32_t before = 0, after = 0;
    bool in_before = expansion_count(first, found, before);
    /* (the declarator-id after the ellipsis is the name declared, not a
       pack it expands: a generic lambda's auto... args inside a function
       whose own pack is args) */
    token_index after_from = found + 1;
    if (after_from < end && tokens[after_from].kind == token_kind::identifier)
        after_from++;
    bool in_after = expansion_count(after_from, end, after);
    for (auto seq : d.elements()) {
        if (!seq.decl_specifier_seq())
            continue;
        entity_index pack = find_pack(invented_parameter_name(seq));
        if (pack) {
            uint32_t n = entity_table[pack].member_count;
            if (in_before && before != n)
                return not_supported_because(
                    d, "temp.variadic",
                    "a pack expansion in a parameter not last or of unequal "
                    "lengths");
            before = n;
            in_before = true;
        }
        break;
    }
    if (!in_before && !in_after)
        return analysis_result::well_formed;
    uint32_t count = before;
    if (in_after)
        count = after;
    /* [temp.variadic]/5: the pack's elements are known (an enclosing
       template's, substituted), so the expansion is one parameter per
       element wherever it is; [temp.deduct.type]/5.7 only keeps a function
       template's own pack before the last parameter from being deduced */
    (void)last;
    if (in_before && in_after && before != after)
        return not_supported_because(
            d, "temp.variadic",
            "a pack expansion in a parameter not last or of unequal lengths");
    ellipsis = found;
    elements = count;
    return analysis_result::well_formed;
}

bool semantic_analysis::has_pack_expansion(SyntaxElement list) const
{
    if (list.is_token())
        return false;
    for (auto child : list.elements())
        if (child.is(preprocessing_op_or_punc::ELLIPSIS))
            return true;
    return false;
}

analysis_result semantic_analysis::expansion_element_expression(
    SyntaxElement pattern, uint32_t i, expression_meaning &m)
{
    expansion_scope scope(*this, true, i);
    return expression(pattern, m);
}

/* the tokens of a syntax child */
static void child_tokens(const syntax_tree &tree, syntax_child c,
                         token_index &first, token_index &end)
{
    if (c.is_token()) {
        first = token_index{c.index()};
        end = first + 1;
        return;
    }
    first = tree[c.node()].first_token;
    end = tree[c.node()].end_token;
}

/*
 * [expr.prim.fold]/1: "A fold expression performs a fold of a pack over a
 * binary operator."  [temp.variadic]/10: "The instantiation of a
 * fold-expression produces:
 *     ((E1 op E2) op ...) op EN for a unary left fold,
 *     E1 op (... op (EN-1 op EN)) for a unary right fold,
 *     (((E op E1) op E2) op ...) op EN for a binary left fold, and
 *     E1 op (... op (EN-1 op (EN op E))) for a binary right fold.
 * In each case, op is the fold-operator, N is the number of elements in
 * the pack expansion parameters, and each Ei is generated by instantiating
 * the pattern and replacing each pack expansion parameter with its ith
 * element.  For a binary fold-expression, E is generated by instantiating
 * the cast-expression that did not contain an unexpanded pack."
 * Here the operators of [expr.mul] to [expr.log.or], built-in or operator
 * functions ([over.match.oper]), and the built-in comma and assignments on
 * operands of neither class nor enumeration type.
 */
analysis_result semantic_analysis::fold(SyntaxRef n, expression_meaning &m)
{
    SyntaxElement pattern = {}, init = {};
    bool right = false, has_init = false;
    token_index at = 0;
    auto ellipsis = [&](uint32_t i) {
        return n[i].is(preprocessing_op_or_punc::ELLIPSIS);
    };
    uint32_t count = 0;
    if (n.size() == 5 && ellipsis(3)) {
        pattern = n[1];
        at = n[2].token();
        right = true;
    } else if (n.size() == 5 && ellipsis(1)) {
        pattern = n[3];
        at = n[2].token();
    } else if (n.size() == 7 && ellipsis(3)) {
        token_index first = 0, end = 0;
        uint32_t left_count = 0, right_count = 0;
        child_tokens(tree, n[1], first, end);
        bool in_left = expansion_count(first, end, left_count);
        child_tokens(tree, n[5], first, end);
        bool in_right = expansion_count(first, end, right_count);
        if (in_left == in_right)
            return not_supported_because(
                n, "expr.prim.fold",
                "a binary fold with packs in both operands or in neither");
        has_init = true;
        at = n[2].token();
        if (in_left) {
            pattern = n[1];
            init = n[5];
            right = true;
        } else {
            pattern = n[5];
            init = n[1];
        }
    } else {
        return not_supported_because(n, "expr.prim.fold",
                                     "a fold-expression of an unhandled form");
    }
    token_index first = 0, end = 0;
    child_tokens(tree, pattern, first, end);
    if (!n[2].is_token() || !expansion_count(first, end, count))
        return not_supported_because(
            n, "expr.prim.fold",
            "a fold-expression with no operator or no pack to expand");
    preprocessing_op_or_punc op =
        preprocessing_op_or_punc_primary(tokens[at].op_or_punc);
    bool comma = op == preprocessing_op_or_punc::COMMA;
    switch (op) {
    case preprocessing_op_or_punc::PLUS:
    case preprocessing_op_or_punc::MINUS:
    case preprocessing_op_or_punc::STAR:
    case preprocessing_op_or_punc::SLASH:
    case preprocessing_op_or_punc::PERCENT:
    case preprocessing_op_or_punc::CARET:
    case preprocessing_op_or_punc::AMPERSAND:
    case preprocessing_op_or_punc::BAR:
    case preprocessing_op_or_punc::LESS_LESS:
    case preprocessing_op_or_punc::GREATER_GREATER:
    case preprocessing_op_or_punc::EQUAL_EQUAL:
    case preprocessing_op_or_punc::EXCLAMATION_EQUAL:
    case preprocessing_op_or_punc::LESS:
    case preprocessing_op_or_punc::GREATER:
    case preprocessing_op_or_punc::LESS_EQUAL:
    case preprocessing_op_or_punc::GREATER_EQUAL:
    case preprocessing_op_or_punc::AMPERSAND_AMPERSAND:
    case preprocessing_op_or_punc::BAR_BAR:
    case preprocessing_op_or_punc::COMMA:
        break;
    default:
        return not_supported_because(n, "expr.prim.fold",
                                     "a fold-expression over this operator");
    }
    /* the operands: the pattern's instantiations, then E */
    owned_array<expression_meaning> operands;
    for (uint32_t i = 0; i < count; i++) {
        expression_meaning e;
        VTRY(r, expansion_element_expression(pattern, i, e));
        operands.append(e);
    }
    expression_meaning e;
    if (has_init) {
        VTRY(r, expression(init, e));
    }
    /* [over.match.oper]/1: operands of class or enumeration type may call
       operator functions, each step of the fold as a binary expression;
       the comma's own step below; not for an assignment or a comparison ([impl.clang] rejects some of
       those by default) */
    bool as_binary =
        !comma &&
        compound_assignment_operator(op) == preprocessing_op_or_punc::count &&
        op != preprocessing_op_or_punc::EQUAL &&
        op != preprocessing_op_or_punc::EQUAL_EQUAL &&
        op != preprocessing_op_or_punc::EXCLAMATION_EQUAL &&
        op != preprocessing_op_or_punc::LESS &&
        op != preprocessing_op_or_punc::GREATER &&
        op != preprocessing_op_or_punc::LESS_EQUAL &&
        op != preprocessing_op_or_punc::GREATER_EQUAL;
    auto followed = [&](const expression_meaning &x) {
        type::Kind k = type_table[x.type.unqualified()].kind;
        if (k == type::Kind::class_type || k == type::Kind::enumeration)
            return as_binary || comma;
        return k != type::Kind::none;
    };
    for (const expression_meaning &x : operands)
        if (!followed(x))
            return not_supported_because(
                n, "expr.prim.fold",
                "a fold over operands of class, enumeration or unknown type");
    if (has_init && !followed(e))
        return not_supported_because(n, "expr.prim.fold",
                                     "a binary fold with an initial value "
                                     "of class, enum or unknown type");
    if (!count && has_init) {
        m = e;
        return analysis_result::well_formed;
    }
    if (!count) {
        /* /10: "If N is zero for a unary fold-expression, the value of
           the expression is shown in Table 15; if the operator is not
           listed in Table 15, the instantiation is ill-formed." */
        if (comma) {
            /* Table 15: "," gives void() */
            m = expression_meaning();
            m.type = qualified_type::make(
                type_table.fundamental(fundamental_type::void_), cv_none);
            m.category = value_category::prvalue;
            m.evaluation = constness::constant;
            m.value = 0;
            m.node = expression_node(semantic_node::Kind::constant, m, at);
            return analysis_result::well_formed;
        }
        if (op != preprocessing_op_or_punc::AMPERSAND_AMPERSAND &&
            op != preprocessing_op_or_punc::BAR_BAR)
            return ill_formed(n,
                              "an empty expansion for an operator with no "
                              "fallback value",
                              "temp.variadic");
        m = integer_constant(fundamental_type::bool_,
                             op ==
                                 preprocessing_op_or_punc::AMPERSAND_AMPERSAND,
                             n.first_token());
        return analysis_result::well_formed;
    }
    auto combine = [&](expression_meaning lhs, expression_meaning rhs,
                       expression_meaning &out) {
        if (as_binary)
            return binary_of(n, at, op, pattern, lhs, pattern, rhs, out);
        if (!comma)
            return builtin_binary(n, at, op, lhs, rhs, out);
        /* [over.match.oper]/9: an operator, with no viable function is
           the built-in one */
        bool handled = false;
        VTRY(overloaded, binary_operator_function(n, at, op, pattern, lhs,
                                                  pattern, rhs, handled, out));
        if (handled)
            return analysis_result::well_formed;
        if (!unevaluated &&
            (in_constexpr_function() ||
             rhs.evaluation == constness::constant) &&
            destroyed_temporary(lhs))
            return not_supported_because(n, "class.temporary",
                                         "a comma whose discarded left operand "
                                         "is a destroyed temporary, in a "
                                         "constant evaluation");
        /* [expr.comma]/1: "the lhs expression is a discarded-value
           expression"; the result is the rhs operand's */
        out = rhs;
        if (lhs.evaluation != constness::constant &&
            (lhs.evaluation == constness::not_constant ||
             rhs.evaluation != constness::not_constant)) {
            out.evaluation = lhs.evaluation;
            out.entity = 0;
        }
        if (lhs.evaluation != constness::constant)
            out.entity = 0;
        out.beyond_integral_constant = true;
        out.zero_literal = false;
        out.string_literal = 0;
        out.node = expression_node(semantic_node::Kind::comma, out, at,
                                   lhs.node, rhs.node);
        return analysis_result::well_formed;
    };
    expression_meaning acc;
    if (right) {
        uint32_t i = count;
        if (has_init) {
            acc = e;
        } else {
            i--;
            acc = operands[i];
        }
        while (i-- > 0) {
            expression_meaning next;
            VTRY(r, combine(operands[i], acc, next));
            acc = next;
        }
    } else {
        uint32_t i = 0;
        if (has_init) {
            acc = e;
        } else {
            acc = operands[0];
            i = 1;
        }
        for (; i < count; i++) {
            expression_meaning next;
            VTRY(r, combine(acc, operands[i], next));
            acc = next;
        }
    }
    m = acc;
    return analysis_result::well_formed;
}

} // namespace cplusplus
