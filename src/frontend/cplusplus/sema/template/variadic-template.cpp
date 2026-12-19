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

/* type-parameter: type-parameter-key ..._opt identifier_opt (= type-id)_opt
   or template-head type-parameter-key ..._opt identifier_opt (=
   id-expression)_opt; parameter-declaration: decl-specifier-seq,
   identifier or declarator_opt, (= initializer-clause)_opt */
bool SemanticAnalysis::template_parameter_form(
    SyntaxRef p, TemplateParameterParts &out) const
{
    out = TemplateParameterParts();
    if (!p.size())
        return false;
    /* [dcl.fct]/22: a parameter's decl-specifier-seq with a generic
       parameter type placeholder: an invented type template-parameter,
       its type-constraint the placeholder's (abbreviated_parameters) */
    if (p.is(SyntaxKind::DeclSpecifierSeq)) {
        out.type = true;
        out.pack = invented_pack(p);
        for (auto child : p.elements())
            if (child.is(SyntaxKind::PlaceholderTypeSpecifier) &&
                first_element(child.elements()).is(SyntaxKind::TypeConstraint))
                out.constraint = first_element(child.elements());
        return true;
    }
    /* OPTIMIZATION: each parameter's form once */
    OwnedArray<TemplateParameterForm> &forms = template_parameter_forms;
    if (2 * (template_parameter_forms_used + 1) > forms.size()) {
        OwnedArray<TemplateParameterForm> old;
        for (const TemplateParameterForm &f : forms)
            if (f.node)
                old.append(f);
        size_t grown = 256;
        if (!forms.empty())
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
bool SemanticAnalysis::template_parameter_form_of(
    SyntaxRef p, TemplateParameterParts &out) const
{
    out = TemplateParameterParts();
    uint32_t k = 1;
    /* the parameter's parts, read by a cursor: which are there varies */
    OwnedArray<SyntaxElement> part;
    for (SyntaxElement each : p.elements())
        part.append(each);
    out.type = p.is(SyntaxKind::TypeParameter);
    if (out.type) {
        SyntaxElement lead = part[0];
        if (lead.is(SyntaxKind::TypeConstraint)) {
            out.constraint = lead;
        } else if (!lead.is_token()) {
            if (!lead.is(SyntaxKind::TemplateHead) || p.size() < 2 ||
                !first_element(p.elements(1)).is_token())
                return false;
            out.template_template = true;
            out.head = lead;
            k = 2;
        }
    } else if (!part[0].is(SyntaxKind::DeclSpecifierSeq)) {
        return false;
    }
    if (k < p.size() && part[k].is(PreprocessingOpOrPunc::Ellipsis)) {
        out.pack = true;
        k++;
    }
    if (k < p.size() && part[k].is_token() && part[k].is_identifier()) {
        out.named = true;
        out.id = part[k].token();
        k++;
    } else if (!out.type && !out.pack && k < p.size() &&
               part[k].is(SyntaxKind::NoptrDeclarator) && part[k].size() == 2 &&
               first_element(part[k].elements())
                   .is(PreprocessingOpOrPunc::Ellipsis) &&
               last_element(part[k].elements()).is_token() &&
               last_element(part[k].elements()).is_identifier()) {
        /* [temp.param]/17: a non-type template parameter pack, int... N
           (the parser's declarator: the ellipsis, then the name) */
        out.pack = true;
        out.named = true;
        out.id = last_element(part[k].elements()).token();
        k++;
    } else if (!out.type && k < p.size() && !part[k].is_token()) {
        out.has_declarator = true;
        out.declarator = part[k];
        /* [temp.param]/17, [dcl.fct]/21: the pack is the "..." before the
           declarator-id, or where it would be, within any ptr-operators
           and parentheses (int&... R, int (*...F)(int)) */
        out.pack = out.pack || DeclaratorParts(part[k]).ellipsis;
        out.id = declarator_id(part[k]);
        out.named = out.id != 0;
        k++;
    }
    if (k + 2 == p.size() && part[k].is(PreprocessingOpOrPunc::Equal)) {
        out.has_default = true;
        out.default_argument = part[k + 1];
        k += 2;
    }
    return k == p.size();
}

bool SemanticAnalysis::template_head_list(
    SyntaxRef head, OwnedArray<SyntaxRef> &parameters) const
{
    for (SyntaxElement c : head.elements()) {
        if (c.is_token())
            continue;
        if (c.is(SyntaxKind::TypeParameter, SyntaxKind::ParameterDeclaration)) {
            parameters.append(c);
            continue;
        }
        /* (its requires-clause: head_constraint) */
        if (c.is(SyntaxKind::RequiresClause))
            continue;
        if (!c.is(SyntaxKind::TemplateParameterList))
            return false;
        for (SyntaxElement p : c.elements()) {
            if (p.is_token())
                continue;
            if (!p.is(SyntaxKind::TypeParameter,
                      SyntaxKind::ParameterDeclaration))
                return false;
            parameters.append(p);
        }
    }
    return true;
}

bool SemanticAnalysis::template_template_parameter(sema::Declared e) const
{
    const Entity &x = entity_table[e];
    return x.kind == Entity::Kind::TemplateEntity && x.template_record &&
           function_templates[x.template_record].is_parameter;
}

/* [temp.param]/18: "If a template-parameter is a type-parameter with an
   ellipsis prior to its optional identifier ... the template-parameter is
   a template parameter pack" */
bool SemanticAnalysis::template_parameter_is_pack(uint32_t i) const
{
    TemplateParameterParts x;
    return template_parameter_form(template_parameter_nodes[i], x) && x.pack;
}

SemanticAnalysis::TemplateParameterFormKind
SemanticAnalysis::template_parameter_kind(sema::TemplateName t, uint32_t i,
                                          bool &pack,
                                          QualifiedType &value_type) const
{
    uint32_t index =
        function_templates[entity_table[t].template_record].first_parameter + i;
    pack = template_parameter_is_pack(index);
    Optional<sema::Declared> e = template_parameter_entities[index];
    value_type = QualifiedType();
    if (entity_table[e].kind == Entity::Kind::TypedefName)
        return TemplateParameterFormKind::Type;
    if (entity_table[e].kind == Entity::Kind::TemplateEntity)
        return TemplateParameterFormKind::Template;
    value_type = entity_table[e].type;
    return TemplateParameterFormKind::Value;
}

bool SemanticAnalysis::template_argument_declaration(
    sema::TemplateName t, uint32_t i, sema::TemplateName named,
    Optional<sema::Declared> &declared) const
{
    declared = {};
    Optional<sema::Declared> parameter = template_parameter_entities
        [function_templates[entity_table[t].template_record].first_parameter +
         i];
    const Entity &p = entity_table[parameter];
    const Entity &a = entity_table[named];
    if (p.kind != Entity::Kind::TemplateEntity || !p.template_record ||
        a.kind != Entity::Kind::TemplateEntity || !a.template_record)
        return false;
    uint32_t count = template_parameter_count(declared_of(index_of(parameter)));
    bool same = count == template_parameter_count(named);
    bool types_only = true;
    for (uint32_t k = 0; k < count; k++) {
        bool pack = false;
        QualifiedType value_type;
        TemplateParameterFormKind kind = template_parameter_kind(
            template_name_of(index_of(parameter)), k, pack, value_type);
        types_only = types_only && kind == TemplateParameterFormKind::Type;
        if (!same || k >= template_parameter_count(named))
            continue;
        bool other_pack = false;
        QualifiedType other_type;
        TemplateParameterFormKind other =
            template_parameter_kind(named, k, other_pack, other_type);
        same = kind == other && pack == other_pack &&
               (kind == TemplateParameterFormKind::Type ||
                (kind == TemplateParameterFormKind::Value &&
                 value_type == other_type));
    }
    if (same)
        return true;
    if (!types_only)
        return false;
    declared = declared_or_none(index_of(parameter));
    return true;
}

/* whether t is the name of a template parameter pack */
bool SemanticAnalysis::names_template_parameter_pack(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference ||
        r.kind == Type::Kind::Pointer || r.kind == Type::Kind::Array)
        return names_template_parameter_pack(r.operand);
    /* ([temp.variadic]/5: node<T>'s T, not expanded within it) */
    if (r.kind == Type::Kind::Dependent && r.entity &&
        entity_table[r.entity].kind == Entity::Kind::TemplateSpecialization &&
        entity_table[r.entity].instantiation) {
        const InstantiationRecord &x =
            instantiations[entity_table[r.entity].instantiation];
        for (const TemplateArgument &a :
             template_arguments.run(x.first_argument, x.argument_count)) {
            if (a.kind == TemplateArgument::KindT::Type && !a.template_entity &&
                names_template_parameter_pack(a.type))
                return true;
        }
        return false;
    }
    if (r.kind != Type::Kind::TemplateParameter)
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
SemanticAnalysis::TemplateArgument
SemanticAnalysis::make_pack(CheckedSpan<const TemplateArgument> elements)
{
    auto count = elements.size();
    TemplateArgument a;
    a.kind = TemplateArgument::KindT::Pack;
    a.count = count;
    if (!count)
        return a;
    canonical_packs_by_key.update(
        canonical_packs, [&](const TemplateArgument &p) {
            return instantiation_bucket({}, pack_arguments.data() + p.value,
                                        p.count);
        });
    for (uint32_t k = canonical_packs_by_key.first(
             instantiation_bucket({}, elements.data(), count));
         k; k = canonical_packs_by_key.after(k)) {
        const TemplateArgument &prior = canonical_packs[k - 1];
        if (prior.count != count)
            continue;
        bool same = true;
        for (uint32_t i = 0; i < count && same; i++)
            same = pack_arguments[prior.value + i] == elements[i];
        if (same)
            return prior;
    }
    a.value = pack_arguments.size();
    for (const auto &element : elements)
        pack_arguments.append(element);
    canonical_packs.append(a);
    return a;
}

Optional<sema::Pack>
SemanticAnalysis::make_bound_pack(sema::Scope scope, uint32_t name,
                                  CheckedSpan<const EntityIndex> elements)
{
    auto count = elements.size();
    EntityIndex e = new_pack(name, scope);
    entity_table[e].value = pack_elements.size();
    entity_table[e].member_count = count;
    entity_table[e].defined = true;
    /* (its elements are an instantiation's arguments) */
    entity_table[e].argument_bound = true;
    for (EntityIndex element : elements)
        pack_elements.append(declared_of(element));
    entity_table.bind(scope, name, e);
    return pack_or_none(e);
}

Optional<sema::Pack> SemanticAnalysis::find_pack(uint32_t name) const
{
    /* (as lookup_unqualified: a member-specification's names first) */
    sema::Scope start = current_scope;
    if (is_namespace(declared_or_none(start)) && defining_class)
        start = scope_of(defining_class);
    /* (a member class template's specialization, defined in its enclosing
       class's scope: the specialization's own scope holds its parameters'
       packs, as lookup_unqualified) */
    for (sema::Scope s = scope_of(defining_class);
         !s.is_global() && !is_namespace(declared_or_none(start));
         s = entity_table[s].enclosing)
        if (entity_table[s].enclosing == start) {
            start = scope_of(defining_class);
            break;
        }
    for (sema::Scope s = start;; s = s.parent()) {
        EntityIndex e = entity_table.find(s, name);
        if (e) {
            if (entity_table[e].kind != Entity::Kind::Pack)
                return {};
            if (entity_table[e].argument_bound)
                argument_named = true;
            return pack_or_none(e);
        }
        if (s.is_global())
            return {};
    }
}

static bool token_is(TokenStream &tokens, TokenIndex t,
                     PreprocessingOpOrPunc op)
{
    return is_operator(tokens[t], op);
}

static bool token_opens(TokenStream &tokens, TokenIndex t)
{
    return token_is(tokens, t, PreprocessingOpOrPunc::LeftParenthesis) ||
           token_is(tokens, t, PreprocessingOpOrPunc::LeftBracket) ||
           token_is(tokens, t, PreprocessingOpOrPunc::LeftBrace);
}

static bool token_closes(TokenStream &tokens, TokenIndex t)
{
    return token_is(tokens, t, PreprocessingOpOrPunc::RightParenthesis) ||
           token_is(tokens, t, PreprocessingOpOrPunc::RightBracket) ||
           token_is(tokens, t, PreprocessingOpOrPunc::RightBrace);
}

/* [temp.variadic]/5: the pattern of the pack expansion whose ellipsis is at
   `ellipsis`, within [first, ellipsis): back to the comma or opening
   bracket that begins its list element (g<A, Ts>(xs)...: the angle
   brackets of a template-argument-list are its own) */
static TokenIndex inner_pattern_start(TokenStream &tokens, TokenIndex first,
                                      TokenIndex ellipsis)
{
    uint32_t depth = 0, angles = 0;
    for (TokenIndex t = ellipsis; t > first; t--) {
        TokenIndex p = t - 1;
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
        if (token_is(tokens, p, PreprocessingOpOrPunc::Greater))
            angles++;
        else if (token_is(tokens, p, PreprocessingOpOrPunc::GreaterGreater))
            angles += 2;
        else if (token_is(tokens, p, PreprocessingOpOrPunc::Less)) {
            if (!angles)
                return t;
            angles--;
        } else if (token_is(tokens, p, PreprocessingOpOrPunc::Comma) && !angles)
            return t;
    }
    return first;
}

/* [temp.variadic]/7: "All of the packs expanded by a pack expansion shall
   have the same number of arguments specified." */
bool SemanticAnalysis::expansion_count(TokenIndex first, TokenIndex end,
                                       uint32_t &count,
                                       Optional<bool &> own) const
{
    bool found = false;
    count = 0;
    /* [temp.variadic]/5: the packs of an inner pack expansion whose pattern
       is more than a name (f(g<Ts>(xs)...)...) are its own: [from, to] */
    OwnedArray<TokenIndex> inner;
    for (TokenIndex t = first; t < end; t++) {
        if (!token_is(tokens, t, PreprocessingOpOrPunc::Ellipsis))
            continue;
        /* (a declarator's T ...A, sizeof...(Ts), a fold-expression's
           operator ...: not such an expansion) */
        if (t == first ||
            (t + 1 < end && tokens[t + 1].kind == TokenKind::Identifier))
            return false;
        TokenIndex before = t - 1;
        /* [expr.sizeof]/5: sizeof...(Ts) names Ts, expands none */
        if (syntax_parser.keyword_of(tokens[before]) ==
            StandardKeyword::Sizeof) {
            TokenIndex close = t + 1;
            while (close < end &&
                   !token_is(tokens, close,
                             PreprocessingOpOrPunc::RightParenthesis))
                close++;
            inner.append(before);
            inner.append(close);
            continue;
        }
        if (!token_closes(tokens, before) &&
            tokens[before].kind != TokenKind::Identifier &&
            !token_is(tokens, before, PreprocessingOpOrPunc::Greater))
            return false;
        if (tokens[before].kind == TokenKind::Identifier &&
            syntax_parser.keyword_of(tokens[before]) != StandardKeyword::None)
            return false;
        inner.append(inner_pattern_start(tokens, first, t));
        inner.append(t);
    }
    for (TokenIndex t = first; t < end; t++) {
        bool in_inner = false;
        for (size_t i = 0; i < inner.size(); i += 2)
            if (t >= inner[i] && t <= inner[i + 1])
                in_inner = true;
        if (in_inner)
            continue;
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        /* (a member's name after . -> or ::) */
        if (t > first &&
            (token_is(tokens, t - 1, PreprocessingOpOrPunc::Dot) ||
             token_is(tokens, t - 1, PreprocessingOpOrPunc::Arrow) ||
             token_is(tokens, t - 1, PreprocessingOpOrPunc::ColonColon)))
            continue;
        Optional<sema::Pack> e = find_pack(tokens.identifier(t));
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

AnalysisResult SemanticAnalysis::parameter_pack_expansion(SyntaxRef d,
                                                          bool last,
                                                          uint32_t &elements,
                                                          TokenIndex &ellipsis)
{
    elements = 0;
    ellipsis = 0;
    TokenIndex first = d.first_token(), end = d.end_token();
    /* [dcl.fct]/21: the ellipsis of a function parameter pack is the
       declarator's; one in the decl-specifier-seq is a template
       argument's (tuple<Ts...>&) */
    TokenIndex from = first;
    if (d.size() &&
        first_element(d.elements()).is(SyntaxKind::DeclSpecifierSeq))
        from = first_element(d.elements()).end_token();
    /* an ellipsis in a function type's parameter list (R f(Args...)) is
       that type's, not the declarator's */
    OwnedArray<TokenIndex> nested;
    OwnedArray<SyntaxElement> work;
    for (auto child : d.elements())
        work.append(child);
    while (!work.empty()) {
        SyntaxElement x = work.back();
        work.resize(work.size() - 1);
        if (x.is_token())
            continue;
        if (x.is(SyntaxKind::ParametersAndQualifiers)) {
            nested.append(x.first_token());
            nested.append(x.end_token());
            continue;
        }
        for (auto child : x.elements())
            work.append(child);
    }
    auto in_nested = [&](TokenIndex t) {
        for (size_t i = 0; i < nested.size(); i += 2)
            if (t >= nested[i] && t < nested[i + 1])
                return true;
        return false;
    };
    TokenIndex found = 0;
    uint32_t ellipses = 0;
    for (TokenIndex t = from; t < end; t++)
        /* ([expr.sizeof]/5: sizeof... (Ts) is no declarator's ellipsis) */
        if (token_is(tokens, t, PreprocessingOpOrPunc::Ellipsis) &&
            !in_nested(t) &&
            !(t > first && syntax_parser.keyword_of(tokens[t - 1]) ==
                               StandardKeyword::Sizeof)) {
            found = t;
            ellipses++;
        }
    if (ellipses != 1)
        return AnalysisResult::WellFormed;
    uint32_t before = 0, after = 0;
    bool in_before = expansion_count(first, found, before);
    /* (the declarator-id after the ellipsis is the name declared, not a
       pack it expands: a generic lambda's auto... args inside a function
       whose own pack is args) */
    TokenIndex after_from = found + 1;
    if (after_from < end && tokens[after_from].kind == TokenKind::Identifier)
        after_from++;
    bool in_after = expansion_count(after_from, end, after);
    for (auto seq : d.elements()) {
        if (!seq.decl_specifier_seq())
            continue;
        Optional<sema::Pack> pack = find_pack(invented_parameter_name(seq));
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
        return AnalysisResult::WellFormed;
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
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::has_pack_expansion(SyntaxElement list) const
{
    if (list.is_token())
        return false;
    for (auto child : list.elements())
        if (child.is(PreprocessingOpOrPunc::Ellipsis))
            return true;
    return false;
}

AnalysisResult
SemanticAnalysis::expansion_element_expression(SyntaxElement pattern,
                                               uint32_t i, ExpressionMeaning &m)
{
    ExpansionScope scope(*this, true, i);
    return expression(pattern, m);
}

/* the tokens of a syntax child */
static void child_tokens(const SyntaxTree &tree, SyntaxChild c,
                         TokenIndex &first, TokenIndex &end)
{
    if (c.is_token()) {
        first = TokenIndex{c.index()};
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
AnalysisResult SemanticAnalysis::fold(SyntaxRef n, ExpressionMeaning &m)
{
    SyntaxElement pattern = {}, init = {};
    bool right = false, has_init = false;
    TokenIndex at = 0;
    /* ( e op ... ), ( ... op e ), ( e op ... op i ): the parts by their
       place in these forms */
    OwnedArray<SyntaxElement> part;
    for (SyntaxElement each : n.elements())
        part.append(each);
    auto ellipsis = [&](uint32_t i) {
        return part[i].is(PreprocessingOpOrPunc::Ellipsis);
    };
    uint32_t count = 0;
    if (n.size() == 5 && ellipsis(3)) {
        pattern = part[1];
        at = part[2].token();
        right = true;
    } else if (n.size() == 5 && ellipsis(1)) {
        pattern = part[3];
        at = part[2].token();
    } else if (n.size() == 7 && ellipsis(3)) {
        TokenIndex first = 0, end = 0;
        uint32_t left_count = 0, right_count = 0;
        child_tokens(tree, part[1], first, end);
        bool in_left = expansion_count(first, end, left_count);
        child_tokens(tree, part[5], first, end);
        bool in_right = expansion_count(first, end, right_count);
        if (in_left == in_right)
            return not_supported_because(
                n, "expr.prim.fold",
                "a binary fold with packs in both operands or in neither");
        has_init = true;
        at = part[2].token();
        if (in_left) {
            pattern = part[1];
            init = part[5];
            right = true;
        } else {
            pattern = part[5];
            init = part[1];
        }
    } else {
        return not_supported_because(n, "expr.prim.fold",
                                     "a fold-expression of an unhandled form");
    }
    TokenIndex first = 0, end = 0;
    child_tokens(tree, pattern, first, end);
    if (!first_element(n.elements(2)).is_token() ||
        !expansion_count(first, end, count))
        return not_supported_because(
            n, "expr.prim.fold",
            "a fold-expression with no operator or no pack to expand");
    PreprocessingOpOrPunc op =
        preprocessing_op_or_punc_primary(tokens[at].op_or_punc);
    bool comma = op == PreprocessingOpOrPunc::Comma;
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
    case PreprocessingOpOrPunc::Star:
    case PreprocessingOpOrPunc::Slash:
    case PreprocessingOpOrPunc::Percent:
    case PreprocessingOpOrPunc::Caret:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::Bar:
    case PreprocessingOpOrPunc::LessLess:
    case PreprocessingOpOrPunc::GreaterGreater:
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::AmpersandAmpersand:
    case PreprocessingOpOrPunc::BarBar:
    case PreprocessingOpOrPunc::Comma:
        break;
    default:
        return not_supported_because(n, "expr.prim.fold",
                                     "a fold-expression over this operator");
    }
    /* the operands: the pattern's instantiations, then E */
    OwnedArray<ExpressionMeaning> operands;
    for (uint32_t i = 0; i < count; i++) {
        ExpressionMeaning e;
        VTRY(r, expansion_element_expression(pattern, i, e));
        operands.append(e);
    }
    ExpressionMeaning e;
    if (has_init) {
        VTRY(r, expression(init, e));
    }
    /* [over.match.oper]/1: operands of class or enumeration type may call
       operator functions, each step of the fold as a binary expression;
       the comma's own step below; not for an assignment or a comparison ([impl.clang] rejects some of
       those by default) */
    bool as_binary =
        !comma &&
        compound_assignment_operator(op) == PreprocessingOpOrPunc::Count &&
        op != PreprocessingOpOrPunc::Equal &&
        op != PreprocessingOpOrPunc::EqualEqual &&
        op != PreprocessingOpOrPunc::ExclamationEqual &&
        op != PreprocessingOpOrPunc::Less &&
        op != PreprocessingOpOrPunc::Greater &&
        op != PreprocessingOpOrPunc::LessEqual &&
        op != PreprocessingOpOrPunc::GreaterEqual;
    auto followed = [&](const ExpressionMeaning &x) {
        Type::Kind k = type_table[x.type.unqualified()].kind;
        if (k == Type::Kind::ClassType || k == Type::Kind::Enumeration)
            return as_binary || comma;
        return k != Type::Kind::None;
    };
    for (const ExpressionMeaning &x : operands)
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
        return AnalysisResult::WellFormed;
    }
    if (!count) {
        /* /10: "If N is zero for a unary fold-expression, the value of
           the expression is shown in Table 15; if the operator is not
           listed in Table 15, the instantiation is ill-formed." */
        if (comma) {
            /* Table 15: "," gives void() */
            m = ExpressionMeaning();
            m.type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none);
            m.category = ValueCategory::Prvalue;
            m.evaluation = Constness::Constant;
            m.value = 0;
            m.node = expression_node(SemanticNode::Kind::Constant, m, at);
            return AnalysisResult::WellFormed;
        }
        if (op != PreprocessingOpOrPunc::AmpersandAmpersand &&
            op != PreprocessingOpOrPunc::BarBar)
            return ill_formed(n,
                              "an empty expansion for an operator with no "
                              "fallback value",
                              "temp.variadic");
        m = integer_constant(FundamentalType::Bool,
                             op == PreprocessingOpOrPunc::AmpersandAmpersand,
                             n.first_token());
        return AnalysisResult::WellFormed;
    }
    auto combine = [&](ExpressionMeaning lhs, ExpressionMeaning rhs,
                       ExpressionMeaning &out) {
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
            return AnalysisResult::WellFormed;
        if (!unevaluated &&
            (in_constexpr_function() ||
             rhs.evaluation == Constness::Constant) &&
            destroyed_temporary(lhs))
            return not_supported_because(n, "class.temporary",
                                         "a comma whose discarded left operand "
                                         "is a destroyed temporary, in a "
                                         "constant evaluation");
        /* [expr.comma]/1: "the lhs expression is a discarded-value
           expression"; the result is the rhs operand's */
        out = rhs;
        if (lhs.evaluation != Constness::Constant &&
            (lhs.evaluation == Constness::NotConstant ||
             rhs.evaluation != Constness::NotConstant)) {
            out.evaluation = lhs.evaluation;
            out.entity = {};
        }
        if (lhs.evaluation != Constness::Constant)
            out.entity = {};
        out.beyond_integral_constant = true;
        out.zero_literal = false;
        out.string_literal = 0;
        out.node = expression_node(SemanticNode::Kind::Comma, out, at, lhs.node,
                                   rhs.node);
        return AnalysisResult::WellFormed;
    };
    ExpressionMeaning acc;
    if (right) {
        uint32_t i = count;
        if (has_init) {
            acc = e;
        } else {
            i--;
            acc = operands[i];
        }
        while (i-- > 0) {
            ExpressionMeaning next;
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
            ExpressionMeaning next;
            VTRY(r, combine(acc, operands[i], next));
            acc = next;
        }
    }
    m = acc;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
