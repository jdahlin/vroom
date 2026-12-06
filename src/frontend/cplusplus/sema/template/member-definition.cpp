/*
 * member-definition.cpp: [temp.mem.func], [temp.class.spec.mfunc],
 * [temp.static]: members of class templates (and of their partial
 * specializations) defined outside the class, and their definitions per
 * specialization ([temp.inst]).
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/* a function-definition's declarator-id S<A...>::f (behind ptr-operators):
   the simple-template-id, else 0 */
SyntaxRef
semantic_analysis::out_of_class_member(SyntaxRef definition,
                                       optional<token_index &> name) const
{
    SyntaxRef nested = out_of_class_nested(definition, name);
    if (!nested)
        return 0;
    if (nested.size() == 2 && nested[0].is(syntax_kind::simple_template_id))
        return nested[0].index();
    if (nested.size() == 4 && nested[0].is_identifier() &&
        nested[2].is(syntax_kind::simple_template_id))
        return nested[2].index();
    return 0;
}

/* a function-definition's declarator-id X<A...>::Y<B...>::f: the first
   simple-template-id ([temp.mem]/1: a member of a member class template),
   else 0 */
SyntaxRef semantic_analysis::out_of_class_member_class_function(
    SyntaxRef definition) const
{
    SyntaxRef nested = out_of_class_nested(definition, none_value);
    if (!nested || nested.size() != 4 ||
        !nested[0].is(syntax_kind::simple_template_id) ||
        !(nested[2].is(syntax_kind::simple_template_id) ||
          nested[2].is_identifier()))
        return 0;
    return nested[0].index();
}

/* the simple-template-id of the declarator-id S<A...>::m of a
   simple-declaration of one init-declarator (template<class T> int S<T>::m
   = 1;) or of one declarator without an initializer (template<class T> int
   S<T>::m;: [temp.static]/1, a definition, [basic.def]/2), else 0; and the
   member's name */
SyntaxRef semantic_analysis::out_of_class_variable_member(
    SyntaxRef declaration, optional<token_index &> name, bool class_named) const
{
    if (!declaration.is(syntax_kind::simple_declaration))
        return 0;
    /* ([ext:gnu_attributes] before the declaration are not among its
       parts) */
    SyntaxTail parts(declaration, leading_gnu_attributes(declaration));
    if (parts.size() != 3 || !parts[0].is(syntax_kind::decl_specifier_seq) ||
        !parts[1].is(syntax_kind::init_declarator, syntax_kind::qualified_id,
                     syntax_kind::ptr_declarator,
                     syntax_kind::noptr_declarator))
        return 0;
    auto item = parts[1];
    auto q = item;
    if (item.is(syntax_kind::init_declarator)) {
        if (item.size() != 2)
            return 0;
        q = item[0];
    }
    /* (behind ptr-operators: T *S<T>::m) */
    while (q.is(syntax_kind::ptr_declarator) && q.size())
        q = q[q.size() - 1];
    /* ([ext:gnu_attributes] after the declarator-id: S<T>::m
       __attribute__((...))) */
    if (q.is(syntax_kind::noptr_declarator) && q.size() >= 2 &&
        q[0].is(syntax_kind::qualified_id) &&
        q[1].is(syntax_kind::gnu_attribute_specifier))
        q = q[0];
    /* (an array: S<T>::m[], S<T>::m[N]) */
    if (q.is(syntax_kind::noptr_declarator) && q.size() >= 3 && q[0] &&
        q[1].is(preprocessing_op_or_punc::LEFT_BRACKET))
        q = q[0];
    if (!q.is(syntax_kind::qualified_id))
        return 0;
    if (q.size() != 2 || !q[0].is(syntax_kind::nested_name_specifier) ||
        !q[1].is_identifier())
        return 0;
    auto nested = q[0];
    /* ([temp.mem.class]/1: a member of a member class template of a class,
       A::S<T>::m) */
    if (nested.size() == 4 && nested[0].is_identifier() &&
        nested[2].is(syntax_kind::simple_template_id)) {
        if (name)
            name.value() = q[1].token();
        return nested[2].index();
    }
    /* ([temp.static]/1: a static data member of a member class of a class
       template, X<T>::Y::m: the class template's id) */
    if (nested.size() == 4 && nested[0].is(syntax_kind::simple_template_id) &&
        nested[2].is_identifier()) {
        if (name)
            name.value() = q[1].token();
        return nested[0].index();
    }
    /* ([temp.expl.spec]/1: an explicit specialization names the
       specialization by any class name, an alias's too: C::m) */
    bool named = class_named && nested.size() == 2 && nested[0].is_identifier();
    if (nested.size() != 2 ||
        !(nested[0].is(syntax_kind::simple_template_id) || named))
        return 0;
    if (name)
        name.value() = q[1].token();
    /* (an identifier has no node of its own: the nested-name-specifier) */
    if (named)
        return nested.index();
    return nested[0].index();
}

/* a function-definition's declarator-id N::f (behind ptr-operators): the
   nested-name-specifier N::, else 0; and the member's name */
SyntaxRef
semantic_analysis::out_of_class_nested(SyntaxRef definition,
                                       optional<token_index &> name) const
{
    /* ([ext:gnu_attributes] before the declaration are not among its
       parts) */
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    /* (a constructor or destructor has no decl-specifier-seq) */
    size_t count = parts.size(), at = count - 2;
    /* ([dcl.decl]/4: a trailing requires-clause after the declarator) */
    if (count >= 3 &&
        parts[static_cast<uint32_t>(at)].is(syntax_kind::requires_clause)) {
        count--;
        at--;
    }
    if ((count != 3 && count != 2) ||
        parts[static_cast<uint32_t>(at)].is_token() ||
        (count == 3 && !parts[0].is(syntax_kind::decl_specifier_seq)))
        return 0;
    DeclaratorParts d(parts[static_cast<uint32_t>(at)]);
    SyntaxElement nested = d.qualifier();
    if (!d.noptr || !nested)
        return 0;
    SyntaxElement member = d.unqualified();
    /* (an operator function's name is made when the declarator is
       analysed: [over.oper]) */
    bool operator_name = static_cast<bool>(member.operator_function_id());
    bool conversion_name = member.is(syntax_kind::conversion_function_id);
    /* ([class.dtor]/1: ~ and the class's name) */
    bool destructor = member.is(syntax_kind::unqualified_id) &&
                      member.size() == 2 && member[1].is_identifier();
    if (!operator_name && !conversion_name && !destructor &&
        !member.is_identifier())
        return 0;
    if (name && destructor)
        name.value() = member[1].token();
    else if (name && operator_name)
        name.value() = member.operator_function_id().operator_keyword().token();
    else if (name && conversion_name)
        name.value() = member[0].token();
    else if (name)
        name.value() = member.token();
    return nested.index();
}

namespace
{

/* [dcl.type.simple]: the fundamental type the simple-type-specifier
   keywords from first to end name; none if another token is among them or
   they name none */
fundamental_type keyword_fundamental(const parser &p, token_stream &tokens,
                                     token_index first, token_index end)
{
    unsigned signed_ = 0, unsigned_ = 0, short_ = 0, long_ = 0, char_ = 0,
             int_ = 0, alone = 0;
    fundamental_type single = fundamental_type::none;
    for (token_index t = first; t < end; t++) {
        switch (p.keyword_of(tokens[t])) {
        case standard_keyword::signed_:
            signed_++;
            break;
        case standard_keyword::unsigned_:
            unsigned_++;
            break;
        case standard_keyword::short_:
            short_++;
            break;
        case standard_keyword::long_:
            long_++;
            break;
        case standard_keyword::char_:
            char_++;
            break;
        case standard_keyword::int_:
            int_++;
            break;
        case standard_keyword::bool_:
            alone++;
            single = fundamental_type::bool_;
            break;
        case standard_keyword::wchar_t_:
            alone++;
            single = fundamental_type::wchar_t_;
            break;
        case standard_keyword::char8_t_:
            alone++;
            single = fundamental_type::char8_t_;
            break;
        case standard_keyword::char16_t_:
            alone++;
            single = fundamental_type::char16_t_;
            break;
        case standard_keyword::char32_t_:
            alone++;
            single = fundamental_type::char32_t_;
            break;
        default:
            return fundamental_type::none;
        }
    }
    unsigned sign = signed_ + unsigned_;
    if (alone) {
        if (alone + sign + short_ + long_ + char_ + int_ != 1)
            return fundamental_type::none;
        return single;
    }
    if (sign > 1 || int_ > 1 || char_ > 1 || (short_ && long_) ||
        (char_ && (short_ || long_ || int_)) || long_ > 2)
        return fundamental_type::none;
    if (char_) {
        if (signed_)
            return fundamental_type::signed_char;
        if (unsigned_)
            return fundamental_type::unsigned_char;
        return fundamental_type::char_;
    }
    if (!sign && !short_ && !long_ && !int_)
        return fundamental_type::none;
    if (short_) {
        if (unsigned_)
            return fundamental_type::unsigned_short_int;
        return fundamental_type::short_int;
    }
    if (long_ == 1) {
        if (unsigned_)
            return fundamental_type::unsigned_long_int;
        return fundamental_type::long_int;
    }
    if (long_ == 2) {
        if (unsigned_)
            return fundamental_type::unsigned_long_long_int;
        return fundamental_type::long_long_int;
    }
    if (unsigned_)
        return fundamental_type::unsigned_int;
    return fundamental_type::int_;
}

} // namespace

void semantic_analysis::written_enum_head(token_index name,
                                          WrittenEnumHead &out) const
{
    token_index key = name;
    while (key.index() &&
           syntax_parser.keyword_of(tokens[key]) != standard_keyword::enum_)
        key = token_index{key.index() - 1};
    standard_keyword scope = syntax_parser.keyword_of(tokens[key + 1]);
    out.scoped =
        scope == standard_keyword::class_ || scope == standard_keyword::struct_;
    token_index first = name + 1;
    if (is_operator(tokens[first], preprocessing_op_or_punc::COLON))
        first++;
    token_index end = first;
    for (;; end++) {
        if (tokens[end].kind == token_kind::end_of_file)
            break;
        if (is_operator(tokens[end], preprocessing_op_or_punc::LEFT_BRACE) ||
            is_operator(tokens[end], preprocessing_op_or_punc::SEMICOLON))
            break;
        common::buffer_string_append(out.base.get(), " ");
        tokens.spelling(end, out.base.get());
    }
    if (first < end)
        out.keyword_base =
            keyword_fundamental(syntax_parser, tokens, first, end);
    else if (out.scoped)
        out.keyword_base = fundamental_type::int_;
}

semantic_analysis::EnumHeadMatch
semantic_analysis::member_enum_head_match(SyntaxRef class_definition,
                                          token_index name) const
{
    WrittenEnumHead defined;
    written_enum_head(name, defined);
    for (token_index t = class_definition.first_token();
         t < class_definition.end_token(); t++) {
        if (tokens[t].kind != token_kind::identifier ||
            tokens.identifier(t) != tokens.identifier(name))
            continue;
        standard_keyword before = syntax_parser.keyword_of(tokens[t - 1]);
        if (before == standard_keyword::class_ ||
            before == standard_keyword::struct_)
            before = syntax_parser.keyword_of(tokens[t - 2]);
        if (before != standard_keyword::enum_)
            continue;
        WrittenEnumHead declared;
        written_enum_head(t, declared);
        bool declared_fixed = declared.scoped || declared.base.size(),
             defined_fixed = defined.scoped || defined.base.size();
        if (declared.scoped != defined.scoped ||
            declared_fixed != defined_fixed)
            return EnumHeadMatch::different;
        if (declared.base.size() == defined.base.size() &&
            !memcmp(declared.base.data(), defined.base.data(),
                    declared.base.size()))
            return EnumHeadMatch::same;
        if (declared.keyword_base == fundamental_type::none ||
            defined.keyword_base == fundamental_type::none)
            return EnumHeadMatch::unknown;
        if (declared.keyword_base == defined.keyword_base)
            return EnumHeadMatch::same;
        return EnumHeadMatch::different;
    }
    return EnumHeadMatch::unknown;
}

/* a function-definition of a member of a member class of a class template
   (X<T>::Y::f) that has a default argument ([dcl.fct.default]/6: "default
   arguments ... shall not be specified in the definition of a member
   function outside its class") or a qualified type in its decl-specifier-seq
   without typename ([temp.res]/5): neither is judged here */
bool semantic_analysis::member_class_function_unjudged(
    const SyntaxTail &parts) const
{
    size_t last = parts.size() - 1, declarator = last - 1;
    /* ([dcl.decl]/4: a trailing requires-clause behind the declarator) */
    bool constrained = parts[static_cast<uint32_t>(declarator)].is(
        syntax_kind::requires_clause);
    if (constrained)
        declarator--;
    size_t count = parts.size();
    if (constrained)
        count--;
    if (count == 3 && parts[0].is(syntax_kind::decl_specifier_seq)) {
        bool typename_seen = false, qualified = false;
        for (token_index t = parts[0].first_token(); t < parts[0].end_token();
             t++) {
            const token &x = tokens[t];
            if (x.kind == token_kind::operator_or_punctuator &&
                preprocessing_op_or_punc_primary(x.op_or_punc) ==
                    preprocessing_op_or_punc::COLON_COLON)
                qualified = true;
            if (syntax_parser.keyword_of(x) == standard_keyword::typename_)
                typename_seen = true;
        }
        if (qualified && !typename_seen)
            return true;
    }
    bool in_params = false;
    for (token_index t = parts[static_cast<uint32_t>(declarator)].first_token();
         t < parts[static_cast<uint32_t>(declarator)].end_token(); t++) {
        const token &x = tokens[t];
        if (x.kind == token_kind::operator_or_punctuator) {
            preprocessing_op_or_punc op =
                preprocessing_op_or_punc_primary(x.op_or_punc);
            if (op == preprocessing_op_or_punc::LEFT_PARENTHESIS)
                in_params = true;
            else if (in_params && op == preprocessing_op_or_punc::EQUAL)
                return true;
        }
    }
    return false;
}

/*
 * [temp.mem.func]/1: "A member function of a class template may be
 * defined outside of the class template definition in which it is
 * declared."  /1's "the template-arguments are the same as the
 * template-parameters" of its class: template<class T> R S<T>::f(P...)
 * {...}, or of a partial specialization's ([temp.class.spec.mfunc]/1:
 * "The template parameter list of a member of a class template partial
 * specialization shall match the template parameter list of the class
 * template partial specialization.  The template argument list of a member
 * of a class template partial specialization shall match the template
 * argument list of the class template partial specialization."), with the
 * class's parameter names (its body finds them in the class).  Analysed
 * for each specialization of the class there is or will be
 * (define_template_member).
 */
/* the set of member_name_pairs: whether key is in it (inserted when asked) */
bool semantic_analysis::member_name_pair(uint64_t key, bool insert)
{
    owned_array<uint64_t> &set = member_name_pairs;
    if (insert && 2 * (member_name_pairs_used + 1) > set.size()) {
        owned_array<uint64_t> old;
        for (uint64_t k : set)
            if (k)
                old.append(k);
        size_t grown = 1024;
        if (set.size())
            grown = 2 * set.size();
        set.resize(grown);
        for (uint64_t &k : set)
            k = 0;
        member_name_pairs_used = 0;
        for (uint64_t k : old)
            member_name_pair(k, true);
    }
    if (!set.size())
        return false;
    size_t mask = set.size() - 1;
    size_t i = static_cast<size_t>((key * 0x9E3779B97F4A7C15u) >> 20) & mask;
    while (set[i] && set[i] != key)
        i = (i + 1) & mask;
    if (set[i])
        return true;
    if (insert) {
        set[i] = key;
        member_name_pairs_used++;
    }
    return false;
}

bool semantic_analysis::member_writes_name(SyntaxElement member, uint32_t name)
{
    /* OPTIMIZATION: a member asked about a third time is indexed */
    uint32_t at = member.index().index();
    while (member_name_asks.size() <= at)
        member_name_asks.append(0);
    uint64_t node = uint64_t{at} + 1;
    if (member_name_asks[at] < 2) {
        member_name_asks[at]++;
        for (token_index t = member.first_token(); t < member.end_token(); t++)
            if (tokens[t].kind == token_kind::identifier &&
                tokens.identifier(t) == name)
                return true;
        return false;
    }
    if (member_name_asks[at] == 2) {
        member_name_asks[at]++;
        for (token_index t = member.first_token(); t < member.end_token(); t++)
            if (tokens[t].kind == token_kind::identifier)
                member_name_pair(node << 32 | tokens.identifier(t), true);
    }
    return member_name_pair(node << 32 | name, false);
}

analysis_result semantic_analysis::member_definition_of_template(
    SyntaxRef n, SyntaxRef definition, SyntaxRef inner)
{
    entity_index outer = current_scope;
    owned_array<SyntaxRef> parameters;
    /* [class.access]/6: the template-head of a member's definition has the
       member's access too; of C::T<...>::m, at least that of C */
    entity_index head_access = access_class;
    if (definition.is(syntax_kind::function_definition)) {
        SyntaxRef qualified = out_of_class_nested(definition);
        if (qualified && qualified.size() == 4 &&
            qualified[0].is_identifier()) {
            lookup_result first_part = lookup_unqualified(
                tokens.identifier(qualified[0].token()), lookup_filter::any);
            if (first_part.entity && entity_table[first_part.entity].kind ==
                                         entity::Kind::class_type)
                head_access = first_part.entity;
        }
    }
    analysis_result r = analysis_result::well_formed;
    {
        scoped_value<entity_index> access(access_class, head_access);
        VTRY_SET(
            r, template_head_parameters(n, parameters, true, true, true, true));
    }
    /* [temp.static]/1: a static data member's definition is a
       simple-declaration */
    bool variable = definition.is(syntax_kind::simple_declaration);
    SyntaxRef class_member = 0;
    /* [temp.mem.enum]/1: or a member enumeration's definition */
    SyntaxRef enum_nested = 0;
    token_index enum_name = 0;
    if (variable) {
        SyntaxRef only = sole_decl_specifier(definition);
        if (only && only.is(syntax_kind::class_specifier))
            class_member = only;
        enum_nested = out_of_class_member_enum(only, enum_name);
        if (enum_nested && inner)
            return not_supported_because(n, "temp.mem",
                                         "a member enumeration of a member "
                                         "class template defined outside");
    }
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    /* (a constructor or destructor has no decl-specifier-seq) */
    /* ([dcl.decl]/4: a trailing requires-clause, between the declarator and
       the body) */
    size_t unconstrained = parts.size();
    if (!variable && unconstrained >= 3 &&
        parts[static_cast<uint32_t>(unconstrained - 2)].is(
            syntax_kind::requires_clause))
        unconstrained--;
    if (!variable &&
        ((unconstrained != 3 && unconstrained != 2) ||
         !parts[parts.size() - 1].is(syntax_kind::function_body,
                                     syntax_kind::function_try_block)))
        return not_supported_because(
            n, "temp.mem.func",
            "a member definition of a class template of an unhandled form");
    /* [temp.param]/12: "A default template-argument shall not be specified
       in the template-parameter-lists of the definition of a member of a
       class template that appears outside of the member's class." */
    for (SyntaxRef x : parameters)
        if (template_parameter_has_default(x))
            return not_supported_because(x, "temp.param",
                                         "a default template argument on a "
                                         "member's out-of-class definition");
    /* ... nor in the member template's own template-head */
    if (inner) {
        owned_array<SyntaxRef> own;
        VTRY(ri, template_head_parameters(inner, own, true, true, true, true));
        for (SyntaxRef x : own)
            if (template_parameter_has_default(x))
                return ill_formed(x,
                                  "cannot add a default template argument to "
                                  "the definition of a member of a class "
                                  "template",
                                  "temp.param");
    }
    SyntaxRef id = 0;
    token_index class_member_name = 0;
    if (enum_nested) {
        id = SyntaxElement(enum_nested)[SyntaxElement(enum_nested).size() - 2]
                 .index();
    } else if (class_member) {
        id = out_of_class_class_member(class_member, class_member_name,
                                       static_cast<bool>(inner));
    } else if (variable) {
        id = out_of_class_variable_member(definition);
    } else {
        id = out_of_class_member(definition);
        if (!id) {
            id = out_of_class_member_class_function(definition);
            if (id && member_class_function_unjudged(parts))
                return not_supported_because(
                    n, "dcl.fct.default",
                    "an unjudged out-of-class definition of a member class's "
                    "function");
        }
    }
    lookup_result x;
    entity_index named = 0;
    entity_index owner_cls = 0;
    if (!class_member) {
        SyntaxRef nested = enum_nested;
        if (!enum_nested && variable)
            nested = DeclaratorParts::of_declaration(definition)
                         .id.qualified_id()
                         .nested_name_specifier();
        else if (!enum_nested)
            nested = out_of_class_nested(definition);
        if (nested && nested.size() == 4 && nested[0].is_identifier() &&
            nested[2].is(syntax_kind::simple_template_id)) {
            lookup_result q = lookup_unqualified(
                tokens.identifier(nested[0].token()), lookup_filter::any);
            if (q.entity &&
                (entity_table[q.entity].kind == entity::Kind::class_type ||
                 is_namespace(q.entity)))
                owner_cls = q.entity;
        }
    }
    if (owner_cls) {
        SyntaxElement tname = id.simple_template_id().template_name();
        if (!tname || !tname.is_identifier())
            return not_supported_because(
                n, "temp.mem.func",
                "a member definition whose template-id is not resolved");
        x = lookup_qualified(owner_cls, tokens.identifier(tname.token()),
                             lookup_filter::any);
        named = x.unknown_entity;
        if (!named)
            named = x.entity;
        if (x.ambiguous || !named)
            return not_supported_because(
                n, "temp.mem.func",
                "a member definition whose template-id is not resolved");
    } else if (!template_id_name(id, x, named)) {
        return not_supported_because(
            n, "temp.mem.func",
            "a member definition whose template-id is not resolved");
    }
    template_ref ct = class_template_of(named);
    if (!ct) {
        analysis_result refused = not_supported(n, "temp.mem.func");
        if (SyntaxElement template_name =
                id.simple_template_id().template_name())
            template_name_detail(template_name.token(), x, named);
        return refused;
    }
    if (function_templates[ct].name != named)
        return not_supported_because(
            n, "temp.mem.func",
            "the name is a class template's injected-class-name");
    if (function_templates[ct].primary)
        return not_supported_because(n, "temp.mem.func",
                                     "the class is a specialization's pattern");
    used(id.simple_template_id().template_name().token(),
         function_templates[ct].entity);
    entity_index expected_scope = outer;
    if (owner_cls)
        expected_scope = owner_cls;
    /* [class.mfct]/2, [class.static.data]/3: "in a namespace scope enclosing
       the class definition": the class template's namespace is nested in the
       one the definition is in (found through a using-directive) */
    entity_index template_home =
        entity_table[function_templates[ct].entity].enclosing;
    if (!declared_in_scope_of(function_templates[ct].entity, expected_scope) &&
        !(is_namespace(expected_scope) && is_namespace(template_home) &&
          namespace_encloses(expected_scope, template_home)))
        return not_supported_because(
            n, "temp.mem.func",
            "the class template is declared in another scope");
    /* [class.static.data]/1: "The declaration of a static data member
       ... static ... the keyword static shall appear only in its
       declaration in the class" ([dcl.stc]/1: the storage class specifier
       is not part of a definition outside the class): clang, "'static'
       can only be specified inside the class definition" */
    if (variable && !class_member && !enum_nested && definition.size() &&
        definition[0].is(syntax_kind::decl_specifier_seq)) {
        for (auto sp : definition[0].elements())
            if (sp.is(standard_keyword::static_))
                return ill_formed(definition,
                                  "'static' can only be specified inside "
                                  "the class definition",
                                  "class.static.data");
    }
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    {
        scoped_value<entity_index> access(access_class, head_access);
        VTRY_SET(r, template_parameter_scope(n, parameters, outer, 0, index,
                                             scope, first));
    }
    /* the template-id's arguments in terms of the parameters; what they
       record for claims is the template's */
    owned_array<template_argument> arguments;
    partial_arguments++;
    declaring_specializations++;
    r = template_id_arguments_in(id, ct, scope, arguments);
    declaring_specializations--;
    partial_arguments--;
    if (r != analysis_result::well_formed)
        return r;
    uint32_t pattern = 0;
    owned_array<template_argument> deduced;
    partial_arguments++;
    declaring_specializations++;
    {
        scoped_value<SyntaxRef> head(declaring_member_head, n);
        r = matching_specialization(id, ct, arguments.data(),
                                    static_cast<uint32_t>(arguments.size()),
                                    pattern, deduced);
    }
    declaring_specializations--;
    partial_arguments--;
    if (r != analysis_result::well_formed)
        return r;
    token_index after_declarator_id = 0;
    if (enum_nested) {
        after_declarator_id = enum_name + 1;
    } else if (class_member) {
        after_declarator_id = class_member_name + 1;
    } else if (variable) {
        after_declarator_id = definition[1].end_token();
        if (definition[1].is(syntax_kind::init_declarator))
            after_declarator_id = definition[1][0].end_token();
    } else {
        token_index name = 0;
        out_of_class_member(definition, name);
        after_declarator_id = name + 1;
    }
    const template_argument *mine = arguments.data();
    auto mine_count = static_cast<uint32_t>(arguments.size());
    function_template of = function_templates[ct];
    if (pattern) {
        of = function_templates[template_ref::from_number(pattern)];
        mine = deduced.data();
        mine_count = static_cast<uint32_t>(deduced.size());
    }
    /* each argument the parameter of the same position, with the
       class's parameter's name */
    if (!of.definition || !of.parameter_count ||
        mine_count != parameters.size() ||
        of.parameter_count != parameters.size() ||
        !same_template_parameters(first, of.first_parameter,
                                  of.parameter_count))
        return not_supported_because(n, "temp.mem.func",
                                     "a member definition whose parameters do "
                                     "not match the class template's");
    for (uint32_t i = 0; i < mine_count; i++)
        if (!argument_is_parameter(mine[i],
                                   template_parameter_entities[first + i]))
            return not_supported_because(n, "temp.mem.func",
                                         "a member definition whose class "
                                         "arguments are not its parameters");
    /* (a member function or static data member of the class template
       itself takes its own parameter names when instantiated; the other
       members do not yet) */
    /* (a member of a member of the template, A<T>::B<U>::f, not either) */
    bool deeper = false;
    if (inner && definition.is(syntax_kind::function_definition)) {
        SyntaxRef nested = out_of_class_nested(definition, none_value);
        deeper = !nested || nested.size() != 2;
    }
    if ((class_member || enum_nested || pattern || deeper) &&
        parameter_names_after_declarator(definition, after_declarator_id, first,
                                         of.first_parameter, mine_count))
        return not_supported_because(
            n, "basic.lookup.qual",
            "renamed class template parameters used in a member definition");
    if (enum_nested) {
        switch (member_enum_head_match(of.definition, enum_name)) {
        case EnumHeadMatch::same:
            break;
        case EnumHeadMatch::different:
            /* [dcl.enum]/3: "the enum-key and the underlying type shall be
               the same" */
            return ill_formed(n,
                              "each redeclaration of an enumeration shall "
                              "have the same enum-key and underlying type",
                              "dcl.enum");
        case EnumHeadMatch::unknown:
            return not_supported_because(
                n, "dcl.enum",
                "a member enumeration defined with an enum-base spelled "
                "otherwise than declared");
        }
    }
    if (!variable && !inner && of.definition.is(syntax_kind::class_specifier)) {
        /* [temp.mem]/1: "A member template of a class template that is
           defined outside of its class template definition shall be
           specified with a template-head equivalent to that of the class
           template followed by a template-head equivalent to that of the
           member template": a definition with the class's template-head
           alone, of a name only member templates of the class declare
           (each member that writes the name, a template-declaration) */
        token_index name = 0;
        out_of_class_member(definition, name);
        uint32_t wanted = 0;
        if (name && tokens[name].kind == token_kind::identifier)
            wanted = tokens.identifier(name);
        bool by_template = false, by_other = false;
        for (auto member : of.definition.class_specifier()
                               .member_specification()
                               .elements()) {
            if (!wanted || member.is_token())
                continue;
            bool writes = member_writes_name(member, wanted);
            if (writes && member.is(syntax_kind::template_declaration))
                by_template = true;
            else if (writes)
                by_other = true;
        }
        if (by_template && !by_other)
            return ill_formed_at_token(
                name,
                "a member template of a class template defined outside of "
                "its class template definition shall be specified with the "
                "class template's template-head followed by the member "
                "template's",
                "temp.mem");
    }
    if (!variable && !class_member && inner &&
        of.definition.is(syntax_kind::class_specifier)) {
        /* [temp.mem]/1: "shall be specified with a template-head equivalent
           to that of the class template followed by a template-head
           equivalent to that of the member template"; [temp.over.link]/6:
           equivalent heads have corresponding parameters with equivalent
           type-constraints and requires-clauses both there or both not.  The
           members of the class that write the function's name, templates
           with as many parameters: when a constraint is on one head and not
           on the other of each (whether two written constraints are the same
           is not judged here), nothing matches the definition */
        token_index fname = 0;
        out_of_class_member(definition, fname);
        uint32_t fwanted = 0;
        if (fname && tokens[fname].kind == token_kind::identifier)
            fwanted = tokens.identifier(fname);
        bool candidate = false, compatible = false;
        for (auto member : of.definition.class_specifier()
                               .member_specification()
                               .elements()) {
            if (!fwanted || member.is_token())
                continue;
            bool writes = false;
            for (token_index t = member.first_token(); t < member.end_token();
                 t++)
                if (tokens[t].kind == token_kind::identifier &&
                    tokens.identifier(t) == fwanted)
                    writes = true;
            if (!writes)
                continue;
            owned_array<SyntaxRef> pm, pi;
            if (!member.is(syntax_kind::template_declaration) ||
                member.size() < 2 ||
                !member[0].is(syntax_kind::template_head) || !inner.size() ||
                !inner[0].is(syntax_kind::template_head) ||
                !template_head_list(member[0], pm) ||
                !template_head_list(inner[0], pi) || pm.size() != pi.size()) {
                compatible = true;
                continue;
            }
            candidate = true;
            bool differs =
                !head_constraint(member) != !head_constraint(inner) ||
                !trailing_constraint(member) != !trailing_constraint(inner);
            for (size_t i = 0; i < pm.size(); i++) {
                template_parameter_parts u, v;
                if (template_parameter_form(pm[i], u) &&
                    template_parameter_form(pi[i], v) &&
                    !u.constraint != !v.constraint)
                    differs = true;
            }
            if (!differs)
                compatible = true;
        }
        if (candidate && !compatible)
            return ill_formed_at_token(
                fname,
                "out-of-line definition of a member template does not match "
                "any declaration in the class: the template-head is not "
                "equivalent to the declared one",
                "temp.mem");
    }
    if (class_member && inner &&
        of.definition.is(syntax_kind::class_specifier)) {
        /* [temp.mem]/1: the class template's member template the
           definition declares, with the template-head it was declared
           with: found by its name, a member that is a template-declaration
           of the class template (the definition is analysed per
           specialization, which finds the rest; a head with a
           requires-clause, or no such member, is not judged here) */
        uint32_t wanted = tokens.identifier(class_member_name);
        bool found = false;
        /* [temp.class.spec]/6: of a member class C (A<T>::C::B<U*>), C's
           member-specification */
        SyntaxRef holder = of.definition;
        SyntaxElement nested_head =
            class_member.class_specifier().class_head()[1][0];
        if (nested_head.size() == 4) {
            uint32_t member_class = tokens.identifier(nested_head[2].token());
            holder = {};
            for (auto member : of.definition.class_specifier()
                                   .member_specification()
                                   .elements()) {
                if (member.is_token() ||
                    !member.is(syntax_kind::member_declaration))
                    continue;
                SyntaxRef c = sole_decl_specifier(member.index());
                if (!c || !c.is(syntax_kind::class_specifier))
                    continue;
                auto ch = c.class_specifier().class_head();
                if (ch && ch.size() >= 2 && ch[1].is_identifier() &&
                    tokens.identifier(ch[1].token()) == member_class)
                    holder = c;
            }
            if (!holder)
                return not_supported_because(
                    n, "temp.mem",
                    "a member class template of a member class not defined "
                    "in its class");
        }
        for (auto member :
             holder.class_specifier().member_specification().elements()) {
            if (member.is_token() ||
                !member.is(syntax_kind::template_declaration))
                continue;
            if (member.size() >= 2 &&
                member[1].is(syntax_kind::function_definition))
                continue;
            bool writes = member_writes_name(member, wanted);
            if (!writes)
                continue;
            found = true;
            if (head_constraint(member) || trailing_constraint(member))
                return not_supported_because(
                    n, "temp.mem",
                    "a member template definition with a constraint");
        }
        if (!found || head_constraint(inner) || trailing_constraint(inner))
            return not_supported_because(
                n, "temp.mem",
                "a constrained or undeclared out-of-class member template");
    }
    bool nested_member_template =
        !variable && inner && !out_of_class_member(definition) &&
        out_of_class_nested(definition).size() == 4 &&
        out_of_class_nested(definition)[2].is_identifier();
    if (!variable && inner && !out_of_class_member(definition) &&
        !nested_member_template &&
        of.definition.is(syntax_kind::class_specifier)) {
        /* [temp.mem]/1, [basic.lookup.qual]/3: the member class template
           the second template-head and Y<U> name, declared in the class
           with its parameter names: where the definition's differ, a name
           after the declarator-id is the class's or the definition's, not
           judged here (as for the class's own parameters above); the
           definition is analysed for each specialization of the class */
        SyntaxRef nested = out_of_class_nested(definition);
        SyntaxElement y_name = nested[2].simple_template_id().template_name();
        if (!y_name || !y_name.is_identifier())
            return not_supported_because(
                n, "temp.mem",
                "a member class template definition with no template-name");
        uint32_t wanted = tokens.identifier(y_name.token());
        SyntaxRef declared = 0;
        for (auto member : of.definition.class_specifier()
                               .member_specification()
                               .elements()) {
            if (member.is_token())
                continue;
            bool writes = member_writes_name(member, wanted);
            if (!writes)
                continue;
            if (declared || !member.is(syntax_kind::template_declaration) ||
                member.size() != 2 || !member[0].is(syntax_kind::template_head))
                return not_supported_because(
                    n, "temp.mem",
                    "a member class template not declared exactly once as a "
                    "template");
            declared = member.index();
        }
        owned_array<SyntaxRef> mine_parameters, class_parameters;
        if (!declared || !template_head_list(inner[0], mine_parameters) ||
            !template_head_list(declared[0], class_parameters) ||
            mine_parameters.size() != class_parameters.size())
            return not_supported_because(n, "temp.mem",
                                         "a member class template definition "
                                         "with an unmatched template-head");
        token_index declarator_name = 0;
        out_of_class_nested(definition, declarator_name);
        for (uint32_t i = 0; i < mine_parameters.size(); i++) {
            SyntaxRef a = mine_parameters[i], b = class_parameters[i];
            if (!a.is(syntax_kind::type_parameter) ||
                !b.is(syntax_kind::type_parameter))
                return not_supported_because(
                    n, "temp.mem",
                    "a member class template's member with a non-type or "
                    "template parameter");
            /* (class U, or an unnamed class: no name) */
            std::array<uint32_t, 2> names = {0, 0};
            std::array<SyntaxRef, 2> both = {a, b};
            for (int k = 0; k < 2; k++) {
                token_index f = both[static_cast<size_t>(k)].first_token();
                if (both[static_cast<size_t>(k)].end_token() - f == 1)
                    continue;
                if (tokens[f + 1].kind != token_kind::identifier)
                    return not_supported_because(
                        n, "temp.mem",
                        "a member class template parameter of an unhandled "
                        "form");
                names[static_cast<size_t>(k)] = tokens.identifier(f + 1);
            }
            uint32_t a_name = names[0], b_name = names[1];
            if (a_name == b_name)
                continue;
            for (token_index t = declarator_name + 1;
                 t < definition.end_token(); t++)
                if (tokens[t].kind == token_kind::identifier &&
                    (tokens.identifier(t) == a_name ||
                     tokens.identifier(t) == b_name))
                    return not_supported_because(
                        n, "basic.lookup.qual",
                        "renamed member class template parameters used in the "
                        "definition");
        }
    }
    template_member_definition record;
    record.first_parameter = first;
    record.declaration = n;
    record.definition = definition;
    record.inner = inner;
    record.template_entity = function_templates[ct].entity;
    record.pattern = pattern;
    record.member_class = !variable && inner &&
                          !out_of_class_member(definition) &&
                          !nested_member_template;
    return record_template_member(record);
}

/* the class (not a specialization of a class template) that a
   nested-name-specifier names, in the current scope; else 0 */
entity_index semantic_analysis::plain_class_nominated(SyntaxRef nested)
{
    if (!nested.is(syntax_kind::nested_name_specifier))
        return 0;
    size_t u = unsupported.size();
    nominated_scope scope;
    analysis_result r = analysis_result::well_formed;
    /* [class.access]/6, /7: the names of the declarator-id of a member
       defined outside its class are checked as in that class (a private
       nested class is named by the nested-name-specifier) */
    entity_index declarator_context = qualifier_class(nested);
    if (!declarator_context)
        declarator_context = access_class;
    scoped_value<entity_index> member_context(access_class, declarator_context);
    {
        diagnostics_suppressed_if hush(diagnostics, true);
        /* [class.access]/6: the qualified declarator-id of a member's
           definition has the member's access (Outer::Private::member) */
        scoped_value<entity_index> access(
            access_class, qualifier_class(NestedNameSpecifier(nested)));
        r = nested_name_specifier(nested, false).into(scope);
    }
    unsupported.resize(u);
    if (r != analysis_result::well_formed || scope.dependent || scope.global)
        return 0;
    if (!scope.entity ||
        entity_table[scope.entity].kind != entity::Kind::class_type ||
        !entity_table[scope.entity].details().size)
        return 0;
    return scope.entity;
}

/*
 * [temp.mem]/1: "A member template can be defined within or outside its
 * class definition": template<class T> R C::f(P) {...} for a class C that
 * is no template; the definition of the member template C declares, as
 * define_member_template does for a specialization of a class template.
 */
analysis_result semantic_analysis::define_plain_member_template(
    SyntaxRef n, SyntaxRef definition, entity_index c)
{
    /* [class.mfct]/2: in a namespace scope enclosing the class definition */
    if (!namespace_encloses(current_scope, entity_table[c].enclosing))
        return not_supported_because(n, "class.mfct",
                                     "a member template definition outside the "
                                     "class's enclosing namespaces");
    return define_member_template_of(c, n, n, definition, false);
}

/* [class.ctor]/1, [class.dtor]/1: the constructor or destructor of the
   specialization that a definition outside the class defines (they are not
   found by name); 0 for any other member */
entity_index
semantic_analysis::defined_special_member(entity_index specialization,
                                          const template_member_definition &o,
                                          token_index name)
{
    if (tokens.identifier(name) != entity_table[specialization].name)
        return 0;
    entity_index d = entity_table[specialization].details().destructor;
    if (d && (declared_by(d, o.definition) || declared_by(d, o.declaration)))
        return d;
    for (entity_index k : constructors_of(specialization))
        if (declared_by(k, o.definition) || declared_by(k, o.declaration))
            return k;
    return 0;
}

/*
 * [temp.inst]/4: "the implicit instantiation of a class template
 * specialization causes ... the implicit instantiation of the definitions
 * of ... member functions ... when used"; here with the class (as its
 * members defined in it).  The function-definition analysed again where
 * the class's template-parameters' names are its arguments: its
 * nested-name-specifier names the specialization, whose member it defines
 * ([class.mfct]/1), inline as the class's own member functions are
 * ([basic.def.odr]/13: emitted where used, weak).  Errors are the
 * instantiation's, not judged here ([temp.inst]/1; [impl.clang] clang reports
 * them at the definition "in instantiation of" the use): unsupported.
 */
/*
 * [temp.local]/1, [basic.scope.temp]/1: where the member definition o
 * names the class template's parameters otherwise than the class, its
 * names bound to the arguments of specialization x, found while the
 * definition is analysed for it (renamed_parameter)
 */
void semantic_analysis::record_renamed_parameters(
    const template_member_definition &o, const instantiation_record &x)
{
    function_template of =
        function_templates[entity_table[x.template_entity].template_record];
    uint32_t first = x.first_argument;
    if (x.pattern) {
        of = function_templates[template_ref::from_number(x.pattern)];
        first = x.first_deduced;
    }
    if (!x.specialization || !o.first_parameter ||
        !parameters_renamed(o.first_parameter, of.first_parameter,
                            of.parameter_count))
        return;
    for (const renamed_member_definition &d : renamed_member_definitions)
        if (d.definition == o.definition && d.member_of == x.specialization)
            return;
    entity_index scope =
        entity_table.make(entity::Kind::block_scope, 0,
                          entity_table[x.template_entity].enclosing);
    for (uint32_t i = 0; i < of.parameter_count; i++)
        bind_template_argument(
            scope, template_parameter_entities[o.first_parameter + i],
            template_arguments[first + i]);
    renamed_member_definitions.append({.definition = o.definition,
                                       .member_of = x.specialization,
                                       .names = scope,
                                       .class_parameters = of.first_parameter,
                                       .parameter_count = of.parameter_count});
}

/* [class.mfct]/1: the class whose member the definition o defines, for the
   specialization of the class template: the specialization itself, or for
   a member of a member class, X<T>::Y::f, Y of the specialization (0 when
   the specialization has no such class) */
entity_index
semantic_analysis::member_definition_owner(const template_member_definition &o,
                                           entity_index specialization)
{
    SyntaxRef qualifier = out_of_class_nested(o.definition);
    if (!qualifier || qualifier.size() != 4 || o.inner ||
        !qualifier[2].is_identifier())
        return specialization;
    entity_index owner = entity_table.find(
        specialization, tokens.identifier(qualifier[2].token()));
    if (!owner || entity_table[owner].kind != entity::Kind::class_type)
        return entity_index{};
    return owner;
}

analysis_result semantic_analysis::define_template_member(uint32_t member,
                                                          uint32_t index,
                                                          bool recorded)
{
    size_t refusals_before = unsupported.size();
    const template_member_definition o = template_member_definitions[member];
    const instantiation_record x = instantiations.at_index(index);
    if (instantiation_depth >= 64)
        return not_supported_because(
            o.declaration, "temp.inst",
            "member definition instantiations nested too deeply");
    bool member_variable_template =
        o.inner && o.definition.is(syntax_kind::simple_declaration) &&
        out_of_class_variable_member(o.definition);
    if (o.member_class)
        return define_member_of_member_class(member, index, recorded);
    /* [temp.expl.spec]/1.7: a member enumeration explicitly specialized for
       this specialization has that definition, not the template's */
    if (!o.inner && o.definition.is(syntax_kind::simple_declaration)) {
        token_index enum_name = {};
        if (out_of_class_member_enum(sole_decl_specifier(o.definition),
                                     enum_name)) {
            entity_index me = entity_table.find(x.specialization,
                                                tokens.identifier(enum_name));
            for (entity_index e : explicitly_specialized_enumerations)
                if (me && e == me)
                    return analysis_result::well_formed;
        }
        /* [temp.expl.spec]/7: an explicit specialization of a static data
           member (declared or defined before the template's definition) is
           never implicitly instantiated from the template */
        token_index var_name = {};
        if (out_of_class_variable_member(o.definition, var_name)) {
            entity_index mv = entity_table.find(x.specialization,
                                                tokens.identifier(var_name));
            if (mv && entity_table[mv].kind == entity::Kind::variable &&
                entity_table[mv].details().explicitly_instantiated ==
                    entity_details::InstantiationKind::specialization)
                return analysis_result::well_formed;
        }
    }
    /* [temp.expl.spec]/7: an explicit specialization of a member function
       of this specialization, defined before the template's definition, is
       never implicitly instantiated from it (the one function of its
       name) */
    if (!o.inner && o.definition.is(syntax_kind::function_definition) &&
        x.specialization) {
        token_index function_name = member_definition_name(o);
        entity_index home = member_definition_owner(o, x.specialization);
        if (function_name && home) {
            entity_index mf =
                entity_table.find(home, tokens.identifier(function_name));
            if (mf && entity_table[mf].kind == entity::Kind::function &&
                !entity_table[mf].details().next_overload &&
                entity_table[mf].defined &&
                entity_table[mf].details().explicitly_instantiated ==
                    entity_details::InstantiationKind::specialization)
                return analysis_result::well_formed;
        }
    }
    record_renamed_parameters(o, x);
    if (o.inner && !member_variable_template)
        return define_member_template(member, index, recorded);
    function_template of =
        function_templates[entity_table[x.template_entity].template_record];
    uint32_t first = x.first_argument;
    if (x.pattern) {
        of = function_templates[template_ref::from_number(x.pattern)];
        first = x.first_deduced;
    }
    entity_index scope =
        entity_table.make(entity::Kind::block_scope, 0,
                          entity_table[x.template_entity].enclosing);
    bool variable = o.definition.is(syntax_kind::simple_declaration);
    /* [temp.local]/1, [basic.scope.temp]/1: the definition's own parameter
       names ([impl.clang] clang does not find the class's, if they differ) */
    uint32_t names = o.first_parameter;
    for (uint32_t i = 0; i < of.parameter_count; i++)
        bind_template_argument(scope, template_parameter_entities[names + i],
                               template_arguments[first + i]);
    /* a parameter the class's declaration left unnamed: the class's
       members see the class template's names, so the definition's name of it
       is bound there ([temp.local], [basic.scope.temp]) */
    for (uint32_t i = 0; i < of.parameter_count && x.specialization; i++) {
        uint32_t mine =
            entity_table[template_parameter_entities[names + i]].name;
        if (mine &&
            !entity_table[template_parameter_entities[of.first_parameter + i]]
                 .name &&
            !entity_table.find(x.specialization, mine))
            bind_template_argument(x.specialization,
                                   template_parameter_entities[names + i],
                                   template_arguments[first + i]);
    }
    if (o.outer_record) {
        /* (the qualifier's outer class template's parameters, as bound for
           its specialization) */
        const template_member_definition outer =
            template_member_definitions[o.outer_record - 1];
        const instantiation_record ox =
            instantiations[instantiation_ref::from_number(
                o.outer_instantiation)];
        function_template oof =
            function_templates[entity_table[ox.template_entity]
                                   .template_record];
        uint32_t ofirst = ox.first_argument;
        if (ox.pattern) {
            oof = function_templates[template_ref::from_number(ox.pattern)];
            ofirst = ox.first_deduced;
        }
        for (uint32_t i = 0; i < oof.parameter_count; i++)
            bind_template_argument(
                scope, template_parameter_entities[outer.first_parameter + i],
                template_arguments[ofirst + i]);
    }
    instantiation_context context;
    enter_instantiation(context, scope, o.declaration);
    template_member_scope = scope;
    declaration_access = Access::public_;
    instantiating = 0;
    class_instantiating = 0;
    /* [class.access]/6: the whole definition, its return type and
       qualified declarator-id too, has the access of the class whose member
       it defines (declarator_access_class does not follow a
       simple-template-id) */
    scoped_value<entity_index> member_access(access_class, x.specialization);
    analysis_result r = analysis_result::well_formed;
    if (member_variable_template) {
        /* [temp.static]/1: the member variable template of this
           specialization takes the definition (variable_template_definition) */
        r = variable_template_definition(o.inner, o.definition);
        leave_instantiation(context);
        if (r == analysis_result::well_formed)
            return r;
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    }
    if (variable)
        r = simple_declaration(o.definition);
    else {
        /* [temp.inst]/4: a member nobody uses is not instantiated: what
           this definition's body needs waits for its function's use */
        defer_next_body_needs = true;
        /* (a constructor's or destructor's also where the definition
           comes after the specialization, record_template_member) */
        bool special = false;
        token_index declared_name = member_definition_name(o);
        if (declared_name && x.specialization)
            special = tokens.identifier(declared_name) ==
                      entity_table[x.specialization].name;
        bool defer_unneeded =
            (recorded || special) && x.specialization &&
            entity_table[x.specialization].details().explicitly_instantiated !=
                entity_details::InstantiationKind::definition;
        skip_unneeded_member_body = defer_unneeded;
        skipped_member_body = 0;
        r = function_definition(o.definition);
        defer_next_body_needs = false;
        skip_unneeded_member_body = false;
    }
    leave_instantiation(context);
    if (skipped_member_body) {
        postponed_body b = {};
        b.c = x.specialization;
        b.function = skipped_member_body;
        b.member_definition = member + 1;
        b.instantiation = index;
        postponed_bodies.append(b);
        skipped_member_body = 0;
        return analysis_result::well_formed;
    }
    /* the member defined: the class's function this definition declares
       (last_declared may be a name its body declared) */
    entity_index defined = 0;
    if (r == analysis_result::well_formed && variable) {
        SyntaxRef only = sole_decl_specifier(o.definition);
        token_index class_name = 0;
        if (out_of_class_member_enum(only, class_name)) {
            entity_index me = entity_table.find(x.specialization,
                                                tokens.identifier(class_name));
            if (me && entity_table[me].kind == entity::Kind::enumeration &&
                entity_table[me].defined)
                return r;
            r = analysis_result::unsupported;
        } else if (out_of_class_class_member(only, class_name)) {
            entity_index mc = entity_table.find(x.specialization,
                                                tokens.identifier(class_name));
            if (mc && entity_table[mc].kind == entity::Kind::class_type &&
                entity_table[mc].defined)
                return r;
            r = analysis_result::unsupported;
        } else {
            /* [temp.static]/1: the specialization's static data member */
            token_index name = 0;
            out_of_class_variable_member(o.definition, name);
            /* (a member of a member class, X<T>::Y::m: Y's of the
               specialization) */
            entity_index holder = x.specialization;
            SyntaxRef qualifier = DeclaratorParts::of_declaration(o.definition)
                                      .id.qualified_id()
                                      .nested_name_specifier();
            if (qualifier && qualifier.size() == 4 &&
                qualifier[2].is_identifier()) {
                holder = entity_table.find(
                    x.specialization, tokens.identifier(qualifier[2].token()));
                if (!holder ||
                    entity_table[holder].kind != entity::Kind::class_type ||
                    !entity_table[holder].defined)
                    return member_definition_unsupported(
                        o.declaration, recorded, refusals_before);
            }
            entity_index v = entity_table.find(holder, tokens.identifier(name));
            if (v && entity_table[v].kind == entity::Kind::variable &&
                (declared_by(v, o.definition) || declared_by(v, o.declaration)))
                defined = v;
            if (!defined)
                r = analysis_result::unsupported;
        }
    } else if (r == analysis_result::well_formed) {
        token_index name = 0;
        out_of_class_member(o.definition, name);
        /* [class.mfct]/1: a member of a member class Y of the class
           template, X<T>::Y::f: the class is Y of the specialization */
        entity_index owner = x.specialization;
        SyntaxRef qualifier = out_of_class_nested(o.definition);
        if (qualifier && qualifier.size() == 4 && !o.inner &&
            qualifier[2].is_identifier()) {
            owner = entity_table.find(x.specialization,
                                      tokens.identifier(qualifier[2].token()));
            if (!owner ||
                entity_table[owner].kind != entity::Kind::class_type ||
                !entity_table[owner].defined)
                return member_definition_unsupported(o.declaration, recorded,
                                                     refusals_before);
        }
        defined = defined_special_member(owner, o, name);
        if (!defined) {
            uint32_t lookup_id = member_definition_lookup_id(o, name);
            /* (the overload this definition is the member's) */
            entity_index first2 = 0;
            if (lookup_id)
                first2 = entity_table.find(owner, lookup_id);
            for (entity_index f = first2;
                 f && !defined &&
                 entity_table[f].kind == entity::Kind::function;
                 f = entity_table[f].details().next_overload)
                if (declared_by(f, o.definition) ||
                    declared_by(f, o.declaration))
                    defined = f;
        }
        if (!defined)
            r = analysis_result::unsupported;
    }
    if (r == analysis_result::well_formed) {
        /* (a static data member of a class template is weak and emitted
           where used, as an inline variable: [basic.def.odr]/13) */
        if (!entity_table[defined].inline_)
            entity_table[defined].inline_for_linkage = true;
        entity_table[defined].inline_ = true;
        return r;
    }
    return member_definition_unsupported(o.declaration, recorded,
                                         refusals_before);
}

/*
 * [temp.mem]/1: template<class T> template<class U> R X<T>::Y<U>::f(P) {...}
 * for the specialization of X that instantiations[index] made: the
 * definition is a member of the member class template Y of that
 * specialization, recorded for Y's specializations as a member of a class
 * template is (member_definition_of_template), with the qualifier's
 * parameters of X bound to the specialization's arguments.  The second
 * template-head is Y's own, and the qualifier's Y<U> its parameters.
 */
analysis_result
semantic_analysis::define_member_of_member_class(uint32_t member,
                                                 uint32_t index, bool recorded)
{
    size_t refusals_before = unsupported.size();
    const template_member_definition o = template_member_definitions[member];
    entity_index c = instantiations.at_index(index).specialization;
    SyntaxRef nested = out_of_class_nested(o.definition);
    if (!c || !nested || nested.size() != 4 ||
        !nested[2].is(syntax_kind::simple_template_id) ||
        head_constraint(o.inner) || trailing_constraint(o.inner))
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    /* [basic.lookup.qual]/1: Y, looked up in the specialization of X the
       qualifier's X<T> names for these arguments */
    SyntaxRef y_id = nested[2];
    lookup_result found;
    entity_index held = 0;
    if (!template_id_name(y_id, found, held, c))
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    template_ref yt = class_template_of(held);
    if (!yt || function_templates[yt].name != held ||
        function_templates[yt].primary || !function_templates[yt].is_class ||
        !function_templates[yt].definition || entity_table[held].enclosing != c)
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    const function_template d = function_templates[yt];
    used(y_id.simple_template_id().template_name().token(), d.entity);
    owned_array<SyntaxRef> parameters;
    instantiation_context context;
    enter_instantiation(context, entity_table[c].enclosing, o.declaration);
    uint32_t number = 0, first = 0;
    entity_index scope = 0;
    analysis_result r =
        template_head_parameters(o.inner, parameters, true, true, true, true);
    current_scope = c;
    if (r == analysis_result::well_formed)
        r = template_parameter_scope(o.inner, parameters, c, 0, number, scope,
                                     first);
    /* [temp.mem]/1: Y<U>'s arguments, analysed in the scope of the second
       template-head, are its own parameters in order ([temp.class]/3, as
       member_definition_of_template's) */
    owned_array<template_argument> arguments;
    if (r == analysis_result::well_formed) {
        partial_arguments++;
        declaring_specializations++;
        r = template_id_arguments_in(y_id, yt, scope, arguments);
        declaring_specializations--;
        partial_arguments--;
    }
    leave_instantiation(context);
    if (r != analysis_result::well_formed ||
        d.parameter_count != parameters.size() ||
        arguments.size() != parameters.size() ||
        !same_template_parameters(first, d.first_parameter, d.parameter_count))
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    for (uint32_t i = 0; i < parameters.size(); i++)
        if (!argument_is_parameter(arguments[i],
                                   template_parameter_entities[first + i]))
            return member_definition_unsupported(o.declaration, recorded,
                                                 refusals_before);
    token_index declarator_name = 0;
    out_of_class_nested(o.definition, declarator_name);
    if (parameter_names_after_declarator(o.definition, declarator_name + 1,
                                         first, d.first_parameter,
                                         d.parameter_count))
        return not_supported_because(o.declaration, "basic.lookup.qual",
                                     "renamed class parameters used in a "
                                     "member class's member definition");
    template_member_definition record;
    record.first_parameter = first;
    record.declaration = o.declaration;
    record.definition = o.definition;
    record.template_entity = d.entity;
    record.outer_record = member + 1;
    record.outer_instantiation = index + 1;
    return record_template_member(record);
}

/*
 * [basic.lookup.qual]/3: "names following the qualified-id being declared
 * are looked up in the scope of the member's class", which finds the
 * class's template-parameter names (template_parameter_entities[theirs
 * ..]), not this definition's (mine ..), where the two differ: whether the
 * definition writes either name from token after on (such a definition is
 * not analysed)
 */
bool semantic_analysis::parameters_renamed(uint32_t mine, uint32_t theirs,
                                           uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t class_name =
            entity_table[template_parameter_entities[theirs + i]].name;
        if (class_name &&
            entity_table[template_parameter_entities[mine + i]].name !=
                class_name)
            return true;
    }
    return false;
}

bool semantic_analysis::parameter_names_after_declarator(SyntaxRef definition,
                                                         token_index after,
                                                         uint32_t mine,
                                                         uint32_t theirs,
                                                         uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t mine_name =
            entity_table[template_parameter_entities[mine + i]].name;
        uint32_t class_name =
            entity_table[template_parameter_entities[theirs + i]].name;
        /* (a parameter the class's declaration left unnamed has no name
           to confuse the definition's with) */
        if (mine_name == class_name || !class_name)
            continue;
        for (token_index t = after; t < definition.end_token(); t++)
            if (tokens[t].kind == token_kind::identifier &&
                (tokens.identifier(t) == mine_name ||
                 tokens.identifier(t) == class_name))
                return true;
    }
    return false;
}

/* a member definition of a class template recorded, and defined for the
   specializations of the class (of its pattern) defined before it */
analysis_result
semantic_analysis::record_template_member(const template_member_definition &m)
{
    auto member = static_cast<uint32_t>(template_member_definitions.size());
    template_member_definitions.append(m);
    analysis_result result = analysis_result::well_formed;
    /* (by the index of instantiations by template, brought up to date at
       each step: the loop's own instantiations are visited too, as by the
       scan of all it replaces) */
    for (uint32_t k = instantiations_of_templates().first(m.template_entity); k;
         k = instantiations_of_templates().after(k)) {
        const instantiation_record &y =
            instantiations[instantiation_ref::from_number(k)];
        if (y.template_entity != m.template_entity || y.pattern != m.pattern ||
            !y.specialization || y.defining ||
            entity_table[y.specialization].kind != entity::Kind::class_type ||
            !entity_table[y.specialization].defined)
            continue;
        /* [temp.inst]/4: ordinary members of an existing implicit
           specialization wait for use just as they do when the definition
           precedes the specialization.  Constructors and destructors still
           use the existing path: their explicit specializations are not
           tracked by the postponed-name lookup.  Explicit instantiations
           likewise retain their point-of-instantiation handling. */
        token_index name = member_definition_name(m);
        bool special = name && tokens.identifier(name) ==
                                   entity_table[y.specialization].name;
        analysis_result one;
        /* [temp.explicit]/10: an explicit instantiation declaration
           instantiates nothing: its members wait for use, or for the
           explicit instantiation definition, as an implicit
           specialization's (their classes may be incomplete here) */
        entity_details::InstantiationKind explicit_kind =
            entity_table[y.specialization].details().explicitly_instantiated;
        if (special ||
            explicit_kind == entity_details::InstantiationKind::definition ||
            explicit_kind == entity_details::InstantiationKind::specialization)
            one = define_template_member(member, k - 1, false);
        else
            one = defer_or_define_member(member, k - 1, false);
        if (one != analysis_result::well_formed &&
            result == analysis_result::well_formed)
            result = one;
    }
    return result;
}

/* a member's definition outside its class that is not known to be
   well-formed for a specialization of the class: unsupported, and the
   declaration already analysed (recorded) too */
analysis_result semantic_analysis::member_definition_unsupported(
    SyntaxRef declaration, bool recorded, size_t refusals_before)
{
    size_t unsupported_before = unsupported.size();
    /* recorded in unsupported; this function returns its own result */
    (void)not_supported_since(
        declaration, "temp.inst",
        "an out-of-class member definition that fails for a specialization",
        refusals_before);
    if (!recorded)
        return analysis_result::unsupported;
    for (analysed_declaration &d : declarations) {
        if (d.node != declaration || d.result != analysis_result::well_formed)
            continue;
        d.result = analysis_result::unsupported;
        d.first_unsupported = static_cast<uint32_t>(unsupported_before);
        d.has_unsupported = unsupported.size() > unsupported_before;
    }
    return analysis_result::unsupported;
}

/*
 * [temp.mem]/1, [temp.mem.func]/1: the member function template of a
 * class template, defined outside it (template<class T> template<class U>
 * R S<T>::f(P) {...}), for the specialization of the class that
 * instantiations[index] made: the definition of the member template of the
 * specialization that declares it (the declaration's template-head and
 * function type the definition's, [temp.over.link]/7, the same parameter
 * names so that the body finds the declaration's), kept for its
 * specializations (instantiate_definition).
 */
analysis_result semantic_analysis::define_member_template(uint32_t member,
                                                          uint32_t index,
                                                          bool recorded)
{
    const template_member_definition o = template_member_definitions[member];
    entity_index c = instantiations.at_index(index).specialization;
    if (o.definition.is(syntax_kind::simple_declaration)) {
        /* [temp.class.spec]/6: of a member class of the specialization
           (template<class T> template<class U> struct A<T>::C::B<U*>), the
           member class template is C's: C, looked up in the
           specialization */
        SyntaxRef only = sole_decl_specifier(o.definition);
        SyntaxElement nested = only.class_specifier().class_head()[1][0];
        if (c && nested.size() == 4) {
            lookup_result found = lookup_qualified(
                c, tokens.identifier(nested[2].token()), lookup_filter::any);
            if (found.ambiguous || !found.entity ||
                entity_table[found.entity].kind != entity::Kind::class_type)
                return member_definition_unsupported(o.declaration, recorded,
                                                     unsupported.size());
            c = found.entity;
        }
        return define_member_class_template_of(c, o.declaration, o.inner,
                                               o.definition, recorded);
    }
    /* [temp.mem]/1, [basic.lookup.qual]/1: of a member class of the
       specialization (template<class T> template<class U> S<T>::C::f), the
       member template is C's: C, looked up in the specialization */
    SyntaxRef nested = out_of_class_nested(o.definition);
    if (c && nested && nested.size() == 4 && nested[2].is_identifier()) {
        lookup_result found = lookup_qualified(
            c, tokens.identifier(nested[2].token()), lookup_filter::any);
        if (found.ambiguous || !found.entity ||
            entity_table[found.entity].kind != entity::Kind::class_type)
            return member_definition_unsupported(o.declaration, recorded,
                                                 unsupported.size());
        c = found.entity;
        /* [temp.inst]/2: a member class of a class template specialization is
           not instantiated until needed; defer its out-of-class member
           template definitions until the member class itself is defined. */
        if (!entity_table[c].defined)
            return analysis_result::well_formed;
    }
    return define_member_template_of(c, o.declaration, o.inner, o.definition,
                                     recorded, false, member + 1, index + 1);
}

/*
 * [temp.mem]/1: the member class template of a class template, defined
 * outside it (template<class T> template<class U> struct S<T>::X {...};),
 * for the specialization c: the member class template of c that declares X
 * takes the definition, as a class template declared before does
 * (class_template_definition); X<B> is then instantiated as any class
 * template's specialization (instantiate_class).
 */
analysis_result semantic_analysis::define_member_class_template_of(
    entity_index c, SyntaxRef declaration, SyntaxRef inner,
    SyntaxRef definition, bool recorded, bool specialization)
{
    size_t refusals_before = unsupported.size();
    owned_array<SyntaxRef> parameters;
    instantiation_context context;
    enter_instantiation(context, entity_table[c].enclosing, declaration);
    /* [temp.class.spec]/6: the head of a definition where a class encloses
       c (A<T>::C::B<U*>), as define_member_template_of's */
    if (entity_table[current_scope].kind == entity::Kind::class_type)
        template_member_scope = current_scope;
    SyntaxRef only = sole_decl_specifier(definition);
    token_index name_token = 0;
    analysis_result r = analysis_result::well_formed;
    if (!only || !out_of_class_class_member(only, name_token, true) ||
        template_head_parameters(inner, parameters, true, true, true, true) !=
            analysis_result::well_formed ||
        head_constraint(inner) || trailing_constraint(inner)) {
        leave_instantiation(context);
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    }
    uint32_t name = tokens.identifier(name_token);
    current_scope = c;
    /* [temp.class.spec]/5: a partial specialization of the member class
       template, X<U*>: declared in the specialization as one written in
       its class is */
    if (only.class_specifier().class_head()[1][1].is(
            syntax_kind::simple_template_id)) {
        member_partial_class = c;
        r = with_value(defining_class, {}, [&] {
            return class_specialization_definition(inner, only, parameters);
        });
        member_partial_class = 0;
        leave_instantiation(context);
        if (r != analysis_result::well_formed)
            return member_definition_unsupported(declaration, recorded,
                                                 refusals_before);
        return r;
    }
    uint32_t number = 0, first = 0;
    entity_index scope = 0;
    r = template_parameter_scope(inner, parameters, c, name, number, scope,
                                 first);
    leave_instantiation(context);
    entity_index held = entity_table.find(c, name);
    template_ref declared = class_template_of(held);
    if (r != analysis_result::well_formed || !held || !declared ||
        function_templates[declared].name != held ||
        function_templates[declared].primary ||
        !function_templates[declared].is_class)
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    /* [temp.expl.spec]/16: an explicit specialization of the member class
       template for the implicit specialization c replaces the definition
       c's instantiation gave it, once, and before (/7) any specialization
       of it that the old definition would have made */
    bool replaces = false;
    if (function_templates[declared].definition) {
        if (!specialization ||
            function_templates[declared].explicitly_specialized_member ||
            member_template_specialized(declared))
            return member_definition_unsupported(declaration, recorded,
                                                 refusals_before);
        replaces = true;
    }
    const function_template d = function_templates[declared];
    /* [temp.over.link]/6: the same template-head */
    if (entity_table[d.entity].enclosing != c ||
        d.parameter_count != parameters.size() ||
        !same_template_parameters(first, d.first_parameter,
                                  d.parameter_count) ||
        !same_constraints(d.declaration, inner))
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    for (uint32_t i = 0; i < d.parameter_count; i++)
        if (entity_table[template_parameter_entities[first + i]].kind !=
            entity::Kind::template_entity)
            entity_table[template_parameter_entities[first + i]]
                .template_record = declared;
    function_template &record = function_templates[declared];
    record.declaration = inner;
    record.definition = only;
    record.first_parameter = first;
    /* [temp.class.spec.mfunc]/2: "If the primary member template is
       explicitly specialized for a given (implicit) specialization of the
       enclosing class template, the partial specializations of the member
       template are ignored for this specialization of the enclosing class
       template" */
    if (replaces) {
        record.explicitly_specialized_member = true;
        ignore_partial_specializations(declared);
    }
    entity_table[d.entity].defined = true;
    entity_table.add_declaration(d.entity, inner);
    return analysis_result::well_formed;
}

/* whether class template t has a specialization (an instantiation
   record) already */
bool semantic_analysis::member_template_specialized(template_ref t) const
{
    entity_index e = function_templates[t].entity;
    for (uint32_t k = instantiations_of_templates().first(e); k;
         k = instantiations_of_templates().after(k))
        if (instantiations[instantiation_ref::from_number(k)].template_entity ==
            e)
            return true;
    return false;
}

/* the partial specializations of class template t declared so far, no
   longer matched (matching_specialization) */
void semantic_analysis::ignore_partial_specializations(template_ref t)
{
    auto by_primary = [](const function_template &f) { return f.primary; };
    templates_by_primary.update(function_templates, by_primary);
    for (uint32_t n = templates_by_primary.first(t); n;
         n = templates_by_primary.after(n))
        if (function_templates.at_index(n - 1).primary == t)
            function_templates.at_index(n - 1).unusable = true;
}

/* the member template of class c that the template-declaration
   (declaration, whose template-head is inner) defines */
analysis_result semantic_analysis::define_member_template_of(
    entity_index c, SyntaxRef declaration, SyntaxRef inner,
    SyntaxRef definition, bool recorded, bool allow_redefine,
    uint32_t outer_member, uint32_t outer_instantiation)
{
    size_t refusals_before = unsupported.size();
    owned_array<SyntaxRef> parameters;
    instantiation_context context;
    enter_instantiation(context, entity_table[c].enclosing, declaration);
    /* [temp.mem]/1: the head of an out-of-class definition, also where a
       class encloses c (A::B::f) */
    template_member_scope = current_scope;
    if (template_head_parameters(inner, parameters, true, true, true, true) !=
        analysis_result::well_formed) {
        leave_instantiation(context);
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    }
    for (SyntaxRef x : parameters)
        if (template_parameter_has_default(x)) {
            leave_instantiation(context);
            return member_definition_unsupported(declaration, recorded,
                                                 refusals_before);
        }
    current_scope = c;
    uint32_t number = 0, first = 0;
    entity_index scope = 0;
    specified s;
    declarator_meaning m;
    qualified_type type;
    uint32_t lead = leading_gnu_attributes(definition);
    analysis_result r =
        template_parameter_scope(inner, parameters, c, 0, number, scope, first);
    /* (the parameters' scope stands for the namespace of the qualified
       declarator-id, as define_template_member's) */
    template_member_scope = scope;
    /* [temp.local]/1, [basic.scope.temp]/1: the outer template-head's own
       parameter names, where they differ from the class's, name the
       specialization's arguments in the definition: bound in the member
       template's parameter scope, whose parent stays the class */
    if (r == analysis_result::well_formed && outer_member) {
        const template_member_definition od =
            template_member_definitions[outer_member - 1];
        const instantiation_record ox =
            instantiations[instantiation_ref::from_number(outer_instantiation)];
        function_template oof =
            function_templates[entity_table[ox.template_entity]
                                   .template_record];
        uint32_t ofirst = ox.first_argument;
        if (ox.pattern) {
            oof = function_templates[template_ref::from_number(ox.pattern)];
            ofirst = ox.first_deduced;
        }
        for (uint32_t i = 0; od.first_parameter && i < oof.parameter_count;
             i++) {
            entity_index pe =
                template_parameter_entities[od.first_parameter + i];
            if (!entity_table.find(scope, entity_table[pe].name))
                bind_template_argument(scope, pe,
                                       template_arguments[ofirst + i]);
        }
    }
    if (r == analysis_result::well_formed)
        r = function_template_declarator(definition, lead, c, scope, s, m,
                                         type);
    Qualifiers cv = function_cv;
    RefQualifier ref = function_ref;
    bool exceptions_specified = m.exceptions.written;
    bool adds_default_argument = false;
    for (const parameter_meaning &p : function_parameters)
        adds_default_argument = adds_default_argument || p.default_argument;
    leave_instantiation(context);
    bool constructor = (lead < definition.size() &&
                        declares_special_member(c, definition[lead])) ||
                       (lead + 1 < definition.size() &&
                        definition[lead].is(syntax_kind::decl_specifier_seq) &&
                        declares_special_member(c, definition[lead + 1]));
    entity_index held = 0;
    if (r == analysis_result::well_formed && constructor) {
        held = entity_table[c].details().constructor_templates;
    } else if (r == analysis_result::well_formed && m.has_id) {
        held = entity_table.find(c, tokens.identifier(m.id));
        if (held)
            held = member_templates_of(held);
    }
    if (!held)
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    /* the declaration the definition matches: not defined yet, the same
       template-parameters and function type ([temp.over.link]/7) */
    owned_array<template_ref> group;
    function_template_overloads(held, group);
    auto count = static_cast<uint32_t>(parameters.size());
    /* [temp.over.link]: the declaration the template-head and type match;
       or, where a non-type parameter's type is spelled otherwise (libc++'s
       priority_queue names container_type in the class and _Container
       outside it), the one declaration of this signature there is */
    template_ref alike;
    template_ref matched;
    uint32_t alike_count = 0;
    for (template_ref g : group) {
        const function_template f = function_templates[g];
        const entity old = entity_table[f.entity];
        if (old.enclosing != c || !old.has_qualifiers(cv, ref) ||
            old.constexpr_ != s.constexpr_)
            continue;
        /* (one with a requires-clause is matched by it too, never by the
           signature alone) */
        if (!head_constraint(f.declaration) && !head_constraint(inner) &&
            !trailing_constraint(f.declaration) &&
            !trailing_constraint(inner) &&
            equivalent_template(f, inner, first, count, type, true)) {
            alike = g;
            alike_count++;
        }
        if (!matched && (allow_redefine || !f.definition) &&
            equivalent_template(f, inner, first, count, type))
            matched = g;
    }
    if (!matched && alike_count == 1 && !function_templates[alike].definition)
        matched = alike;
    if (matched) {
        /* [dcl.fct.default]/4: "Default arguments shall not be added in
           later declarations of a function template" */
        if (adds_default_argument)
            return ill_formed(declaration,
                              "default arguments shall not be added in later "
                              "declarations of a function template",
                              "dcl.fct.default");
        template_ref g = matched;
        const function_template f = function_templates[g];
        const entity old = entity_table[f.entity];
        bool renamed = false;
        for (uint32_t i = 0; i < f.parameter_count; i++) {
            entity_index pe = template_parameter_entities[first + i];
            entity_index de =
                template_parameter_entities[f.first_parameter + i];
            if (entity_table[pe].name != entity_table[de].name)
                renamed = true;
        }
        if (renamed) {
            VTRY(merged,
                 merge_template_defaults(declaration, f.first_parameter, first,
                                         f.parameter_count, false));
        }
        /* a declaration (template<> template<class U> R C<int>::f(U);)
           redeclares the member template: nothing to define */
        if (definition.is(syntax_kind::simple_declaration)) {
            /* (a deleted template's redeclaration un-deletes it, and the
               exception specifications are not compared: not yet) */
            if (old.deleted || exceptions_specified ||
                (f.definition &&
                 f.definition.is(syntax_kind::function_definition) &&
                 !f.definition.function_definition().function_body().plain()))
                return member_definition_unsupported(declaration, recorded,
                                                     refusals_before);
            return analysis_result::well_formed;
        }
        function_template &record = function_templates[g];
        /* [temp.mem]/1, [temp.constr.decl]/3: the member template's
           associated constraints are its own template-head's, not those of
           an enclosing template's head */
        if (head_constraint(declaration) || head_constraint(inner) ||
            trailing_constraint(inner))
            record.declaration = inner;
        else
            record.declaration = declaration;
        record.definition = definition;
        /* the outer template-head's renamed parameters, bound again in
           each specialization's scope (record_instantiation) */
        if (outer_member) {
            const template_member_definition od =
                template_member_definitions[outer_member - 1];
            const instantiation_record ox =
                instantiations[instantiation_ref::from_number(
                    outer_instantiation)];
            const function_template oof =
                function_templates[entity_table[ox.template_entity]
                                       .template_record];
            bool differs = false;
            for (uint32_t i = 0; od.first_parameter && i < oof.parameter_count;
                 i++)
                if (entity_table
                        [template_parameter_entities[od.first_parameter + i]]
                            .name !=
                    entity_table
                        [template_parameter_entities[oof.first_parameter + i]]
                            .name)
                    differs = true;
            if (differs) {
                record.outer_first_parameter = od.first_parameter;
                record.outer_instantiation = outer_instantiation;
            }
        }
        if (renamed) {
            record.declarator_first_parameter = f.first_parameter + 1;
            record.first_parameter = first;
            entity_table[f.entity].type = type;
            /* [temp.local]/1: specializations named before the definition
               (a call in a member function's body, analysed when the class
               completed) bind the declaration's parameter names; the
               definition's, which its body uses, are bound to the same
               arguments (clang's SymbolManager::acquire<SymExprT> defined
               as acquire<T>) */
            for (uint32_t k = 0; k < instantiations.size(); k++) {
                const instantiation_record &x = instantiations.at_index(k);
                if (x.template_entity != f.entity ||
                    x.argument_count != f.parameter_count || !x.scope)
                    continue;
                for (uint32_t i = 0; i < x.argument_count; i++)
                    bind_template_argument(
                        x.scope, template_parameter_entities[first + i],
                        template_arguments[x.first_argument + i]);
            }
        }
        entity_table[f.entity].defined = true;
        return analysis_result::well_formed;
    }
    return member_definition_unsupported(declaration, recorded,
                                         refusals_before);
}

} // namespace cplusplus
