/*
 * function-address.cpp: [over.over] Address of an overload set.
 *
 * [over.over]/1: "A use of a function name without arguments is resolved
 * to a function, a pointer to function, or a pointer to member function for
 * a specific function that is chosen from a set of selected functions
 * determined based on the target type required in the context (if any), as
 * described below. ... The function name can be preceded by the & operator.
 * [Note 1: Any redundant set of parentheses surrounding the function name is
 * ignored ([expr.prim.paren]).]"  /2: "a non-template function with type F
 * is selected for the function type FT of the target type if F (after
 * possibly applying the function pointer conversion ([conv.fctptr])) is
 * identical to FT."  /4: "Non-member functions and static member functions
 * match targets of function pointer type or reference to function type."
 *
 * The targets analysed: an object or reference initialized, the left side
 * of an assignment, a parameter of a function called, the return value and
 * an explicit type conversion; the names: an unqualified name of an overload
 * set of non-member functions or of function templates ([temp.deduct.funcaddr]);
 * a template-id naming one function template is function_template_id_value's.
 * An argument that is such a name stays an overload set (expression_meaning::
 * overload_name) through overload resolution, where it converts to a
 * parameter of function type by overload_set_sequence, and is resolved
 * for the parameter of the function chosen.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

/* the operand of redundant parentheses */
SyntaxElement without_parentheses(SyntaxElement e)
{
    while (e.is(syntax_kind::primary_expression) && e.size() == 3 &&
           e[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        e = e[1];
    return e;
}

} // namespace

entity_index semantic_analysis::named_overload_set(SyntaxElement e,
                                                   token_index &at) const
{
    auto name = without_parentheses(e);
    if (name.is(syntax_kind::unary_expression) && name.size() == 2 &&
        name[0].is(preprocessing_op_or_punc::AMPERSAND))
        name = without_parentheses(name[1]);
    if (!name.is_identifier())
        return 0;
    at = name.token();
    lookup_result found =
        lookup_unqualified(tokens.identifier(at), lookup_filter::any);
    if (!found.entity || found.unknown || found.ambiguous)
        return 0;
    const entity &first = entity_table[found.entity];
    if (first.kind != entity::Kind::function || !first.details().next_overload)
        return 0;
    return found.entity;
}

bool semantic_analysis::function_set_at(token_index at, function_set &out) const
{
    /* (the name of N::f, the one qualified form named_function_set takes:
       an argument's overload set is kept as its name's token) */
    if (is_scope_operator_before(at)) {
        for (size_t i = overload_qualifiers.size(); i-- > 0;)
            if (overload_qualifiers[i].at == at)
                return scoped_function_set(overload_qualifiers[i].scope, at,
                                           out);
        /* (A::B::f: the names before it, outermost first) */
        std::array<token_index, 8> names;
        size_t count = 0;
        token_index q = at;
        while (is_scope_operator_before(q) &&
               tokens[q - 2].kind == token_kind::identifier) {
            if (count == 8)
                return false;
            names[count++] = q - 2;
            q = q - 2;
        }
        if (!count)
            return false;
        for (size_t i = 0; i < count / 2; i++) {
            token_index x = names[i];
            names[i] = names[count - 1 - i];
            names[count - 1 - i] = x;
        }
        return qualifier_chain_function_set(names.data(), count, at, out);
    }
    out.at = at;
    owned_array<entity_index> declared;
    lookup_result found = with_value(collected_names, &declared, [&] {
        return lookup_unqualified(tokens.identifier(at), lookup_filter::any);
    });
    if (found.ambiguous)
        return false;
    /* [namespace.udir]/6: functions of several namespaces (nominated by
       using-directives) are one overload set; those declared after the
       template being instantiated are told apart only for a call */
    if (!lookup_horizon && functions_of_several_namespaces(found, declared)) {
        for (entity_index d : declared)
            overload_set(d, out.functions);
        return true;
    }
    if (found.unknown) {
        /* function templates of the name, and the functions beside them */
        if (!function_template_of(found.unknown_entity))
            return false;
        function_template_overloads(found.unknown_entity, out.templates);
        /* [namespace.memdef]/3: a friend template declared in a class is
           not found by an unqualified lookup (no argument-dependent lookup
           in an address) */
        owned_array<template_ref> visible;
        for (template_ref t : out.templates)
            if (!function_templates[t].friend_declaration)
                visible.append(t);
        out.templates = static_cast<owned_array<template_ref> &&>(visible);
        inline_set_functions(found.unknown_entity, out.functions);
        if (found.entity)
            overload_set(found.entity, out.functions);
        return true;
    }
    if (!found.entity)
        return false;
    const entity &first = entity_table[found.entity];
    if (first.kind != entity::Kind::function || !first.details().next_overload)
        return false;
    overload_set(found.entity, out.functions);
    return true;
}

/* [expr.prim.id.qual]: ::f or ::operator new[], the global namespace
   (entity 0) nominated by a nested-name-specifier of the one `::` */
bool semantic_analysis::global_function_set(SyntaxElement id,
                                            function_set &out) const
{
    if (id.is_identifier())
        return scoped_function_set(0, id.token(), out);
    auto function = id.operator_function_id();
    if (!function || (function.size() != 2 && function.size() != 4) ||
        !function.symbol().is(standard_keyword::new_,
                              standard_keyword::delete_))
        return false;
    /* (named as operator_function_id names it, for id_expression) */
    bool is_new = function.symbol().is(standard_keyword::new_);
    bool array = function.is_array_form();
    allocation_function kind = allocation_function::delete_;
    if (is_new && array)
        kind = allocation_function::new_array;
    else if (is_new)
        kind = allocation_function::new_;
    else if (array)
        kind = allocation_function::delete_array;
    token_index keyword = function.operator_keyword().token();
    tokens.name_token(keyword, allocation_function_name(kind));
    return scoped_function_set(0, keyword, out);
}

bool semantic_analysis::named_function_set(SyntaxElement e,
                                           function_set &out) const
{
    auto name = without_parentheses(e);
    if (name.is(syntax_kind::unary_expression) && name.size() == 2 &&
        name[0].is(preprocessing_op_or_punc::AMPERSAND))
        name = without_parentheses(name[1]);
    if (name.is_identifier())
        return function_set_at(name.token(), out);
    if (name.is(syntax_kind::qualified_id) && name.size() == 2 &&
        name[0].is(syntax_kind::nested_name_specifier) && name[0].size() == 1)
        return global_function_set(name[1], out);
    if (name.is(syntax_kind::qualified_id) && name.size() == 2 &&
        name[0].is(syntax_kind::nested_name_specifier) &&
        name[1].is_identifier()) {
        /* C::f or N::f: simple nested-name-specifier naming a class or
           namespace */
        SyntaxElement qual = name[0];
        if (qual.size() == 2 && qual[0].is_identifier())
            return qualified_function_set(qual[0].token(), name[1].token(),
                                          out);
        /* A::B::f: each name looked up in the scope the ones before it
           nominate ([basic.lookup.qual]/1), plain names only */
        std::array<token_index, 8> names;
        size_t count = 0;
        for (auto part : NestedNameSpecifier(qual).parts()) {
            if (!part.name.is_identifier() || !part.scoped ||
                part.has_template || count == 8)
                return false;
            names[count++] = part.name.token();
        }
        return qualifier_chain_function_set(names.data(), count,
                                            name[1].token(), out);
    }
    return false;
}

bool semantic_analysis::is_scope_operator_before(token_index at) const
{
    return at.index() >= 2 &&
           tokens[at - 1].kind == token_kind::operator_or_punctuator &&
           preprocessing_op_or_punc_primary(tokens[at - 1].op_or_punc) ==
               preprocessing_op_or_punc::COLON_COLON;
}

bool semantic_analysis::qualifier_chain_function_set(const token_index *names,
                                                     size_t count,
                                                     token_index at,
                                                     function_set &out) const
{
    entity_index scope = 0;
    for (size_t i = 0; i < count; i++) {
        uint32_t name = tokens.identifier(names[i]);
        lookup_result found = lookup_unqualified(name, lookup_filter::any);
        if (i)
            found = lookup_qualified(scope, name, lookup_filter::any);
        if (!found.entity || found.ambiguous || found.unknown)
            return false;
        scope = named_scope(found.entity);
        if (!is_class_entity(scope) && !is_namespace(scope))
            return false;
    }
    return scoped_function_set(scope, at, out);
}

/* [basic.lookup.qual]/1: the scope a nested-name-specifier's name
   nominates: a class or namespace, or the class a typedef-name (an alias, a
   template parameter bound to a class in an instantiation: V8's
   static_cast<Sig>(&T::Process)) denotes */
entity_index semantic_analysis::named_scope(entity_index e) const
{
    if (!e || entity_table[e].kind != entity::Kind::typedef_name)
        return e;
    const struct type &t = type_table[entity_table[e].type.unqualified()];
    if (t.kind == type::Kind::class_type && is_class_entity(t.entity))
        return t.entity;
    return e;
}

bool semantic_analysis::qualified_function_set(token_index qualifier,
                                               token_index at,
                                               function_set &out) const
{
    lookup_result scope =
        lookup_unqualified(tokens.identifier(qualifier), lookup_filter::any);
    if (!scope.entity || scope.ambiguous || scope.unknown)
        return false;
    return scoped_function_set(named_scope(scope.entity), at, out);
}

bool semantic_analysis::scoped_function_set(entity_index c, token_index at,
                                            function_set &out) const
{
    if (!is_class_entity(c) && !is_namespace(c))
        return false;
    lookup_result found =
        lookup_qualified(c, tokens.identifier(at), lookup_filter::any);
    if (found.ambiguous)
        return false;
    out.at = at;
    if (found.unknown) {
        if (!function_template_of(found.unknown_entity) &&
            !member_function_template_of(found.unknown_entity))
            return false;
        function_template_overloads(found.unknown_entity, out.templates);
        inline_set_functions(found.unknown_entity, out.functions);
        if (found.entity)
            overload_set(found.entity, out.functions);
        return !out.templates.empty() || !out.functions.empty();
    }
    if (!found.entity)
        return false;
    const entity &first = entity_table[found.entity];
    if (first.kind != entity::Kind::function)
        return false;
    if (!first.details().next_overload && !first.details().member_templates)
        return false;
    overload_set(found.entity, out.functions);
    if (first.details().member_templates)
        function_template_overloads(first.details().member_templates,
                                    out.templates);
    return true;
}

bool semantic_analysis::overload_set_operand(SyntaxElement e,
                                             expression_meaning &m) const
{
    function_set set;
    if (!named_function_set(e, set))
        return false;
    m = expression_meaning();
    m.overload_name = set.at;
    return true;
}

bool semantic_analysis::function_target(
    qualified_type target, qualified_type &ft,
    optional<entity_index &> member_class) const
{
    if (member_class)
        member_class.value() = 0;
    ft = target;
    const struct type &t = type_table[target.unqualified()];
    if (t.kind == type::Kind::pointer ||
        t.kind == type::Kind::lvalue_reference ||
        t.kind == type::Kind::rvalue_reference) {
        ft = t.operand;
    } else if (t.kind == type::Kind::pointer_to_member) {
        ft = t.operand;
        if (member_class)
            member_class.value() = t.entity;
    }
    return type_table[ft.unqualified()].kind == type::Kind::function;
}

/*
 * [over.over]/2: "a non-template function with type F is selected for the
 * function type FT of the target type if F (after possibly applying the
 * function pointer conversion) is identical to FT"; /3: "the template
 * arguments are deduced ([temp.deduct.funcaddr]) ... if deduction succeeds,
 * the specialization is a function selected"; /5: "if more than one
 * function is selected, any function template specializations in the set
 * are eliminated if the set also contains a function that is not a function
 * template specialization".  Several specializations are chosen among by
 * partial ordering, not analysed.
 */
analysis_result semantic_analysis::select_for_target(
    SyntaxRef at, const function_set &set, qualified_type ft,
    set_selection &how, entity_index &function, template_ref &template_index,
    owned_array<template_argument> &deduced, const char *&why,
    entity_index member_class)
{
    how = set_selection::none;
    function = 0;
    template_index = nullptr;
    why = "over.over";
    if (depends_on_template_parameter(ft)) {
        how = set_selection::unknown;
        why = "temp.dep";
        return analysis_result::well_formed;
    }
    bool close = false;
    /* [over.over]/3 (a pointer to member function): a member function's
       cv-qualifier-seq is kept in the entity, not in its type, so the target
       is compared without the one it has, and the member must have it */
    qualified_type member_target = ft;
    const struct type &target_type = type_table[ft.unqualified()];
    bool member_cv_target =
        member_class && target_type.function_ref == RefQualifier::none;
    if (member_cv_target)
        member_target = qualified_type::make(
            type_table.function_qualified(ft.unqualified(), cv_none,
                                          RefQualifier::none),
            ft.cv());
    for (entity_index f : set.functions) {
        const entity &x = entity_table[f];
        if (member_class) {
            if (!x.nonstatic_member)
                continue;
            if (member_cv_target && (x.member_cv & (cv_const | cv_volatile)) !=
                                        target_type.function_cv)
                continue;
        } else if (x.nonstatic_member) {
            /* /4 (C++20 /5): "Non-member functions and static member
               functions match targets of type 'pointer to function' or
               'reference to function', and non-static member functions
               match targets of type 'pointer to member function'": a
               non-static member is no candidate for a target of
               pointer-to-function type */
            continue;
        }
        /* [over.over]/2: compare after the one-way [conv.fctptr]
           conversion, including when the target is a function reference. */
        qualified_type wanted_type = ft;
        if (member_cv_target)
            wanted_type = member_target;
        bool compatible = type_table[x.type.unqualified()].non_throwing &&
                          differ_in_exceptions(x.type, wanted_type);
        if (x.type.unqualified() == wanted_type.unqualified() || compatible) {
            if (function) {
                how = set_selection::unknown;
                return analysis_result::well_formed;
            }
            function = f;
        } else if (same_parameters(type_table, x.type.unqualified(),
                                   wanted_type.unqualified())) {
            /* A return type or exception specification that differs. */
            close = true;
        }
    }
    if (function) {
        how = set_selection::one;
        return analysis_result::well_formed;
    }
    if (close) {
        how = set_selection::unknown;
        return analysis_result::well_formed;
    }
    for (template_ref t : set.templates) {
        const entity &te = entity_table[function_templates[t].entity];
        if (member_class) {
            if (!te.nonstatic_member)
                continue;
        } else if (!is_namespace(te.enclosing) && te.nonstatic_member) {
            how = set_selection::unknown;
            return analysis_result::well_formed;
        }
        owned_array<template_argument> arguments;
        bool failed = false;
        qualified_type target = ft;
        const struct type &tf = type_table[ft.unqualified()];
        if (member_class && tf.function_cv &&
            tf.function_ref == RefQualifier::none) {
            /* [over.over]/3 (a pointer to member function): the template's
               member function has the target's cv-qualifier-seq, kept in
               the entity, not in its type */
            if ((te.member_cv & (cv_const | cv_volatile)) != tf.function_cv)
                continue;
            target = qualified_type::make(
                type_table.function_qualified(ft.unqualified(), cv_none,
                                              RefQualifier::none),
                ft.cv());
        } else if (member_class && te.member_cv.any(cv_const | cv_volatile))
            continue;
        /* [over.over]/2 with [conv.fctptr]: a noexcept template's
           specialization converts to a target that may throw, so deduce
           against the target made non-throwing */
        const struct type wanted = type_table[target.unqualified()];
        if (type_table[te.type.unqualified()].non_throwing &&
            !wanted.non_throwing) {
            owned_array<qualified_type> parameters;
            for (uint32_t i = 0; i < wanted.parameter_count; i++)
                parameters.append(
                    type_table.parameters(target.unqualified())[i]);
            target = qualified_type::make(
                type_table.function(wanted.operand,
                                    {parameters.data(), parameters.size()},
                                    wanted.variadic, true, wanted.function_cv,
                                    wanted.function_ref),
                target.cv());
        }
        bool placeholder_return = false;
        {
            scoped_value<bool> funcaddr(matching_funcaddr, true);
            VTRY(r, deduce_from_function_type(at, t, target, arguments, failed,
                                              {}, placeholder_return));
        }
        if (failed)
            continue;
        /* [temp.deduct.type]/1: deduction makes P, after substitution, A; a
           return type in a non-deduced context ([temp.deduct.type]/5.1:
           typename HT<String>::MaybeType) is compared only once substituted,
           so the specialization's type must be the target's ([over.over]/2:
           V8's Object::ToString as a Maybe<DirectHandle<String>>(*)(...)
           selects nothing) */
        bool return_type_compared = !placeholder_return;
        if (return_type_compared) {
            entity_index specialization{};
            size_t unsupported_before = unsupported.size();
            analysis_result inst = analysis_result::well_formed;
            {
                diagnostics_suppressed_if hush(diagnostics, true);
                inst = instantiate(
                    at, function_templates[t].entity, arguments.data(),
                    static_cast<uint32_t>(arguments.size()), specialization);
            }
            unsupported.resize(unsupported_before);
            if (inst == analysis_result::ill_formed)
                continue;
            if (inst == analysis_result::well_formed &&
                specialization != entity_index{} &&
                entity_table[specialization].type.unqualified() !=
                    target.unqualified() &&
                entity_table[specialization].type.unqualified() !=
                    ft.unqualified())
                continue;
        }
        if (placeholder_return) {
            /* [temp.deduct.funcaddr]/2: the return type is found by
               instantiating; a specialization of another type, or one that
               cannot be instantiated here, is not the target's */
            /* ([dcl.spec.auto]/12: a template not yet defined has no
               return type to find: not a match, as for clang) */
            if (!function_templates[t].definition)
                continue;
            entity_index specialization = 0;
            size_t unsupported_before = unsupported.size();
            analysis_result inst = analysis_result::well_formed;
            {
                diagnostics_suppressed_if hush(diagnostics, true);
                inst = instantiate(
                    at, function_templates[t].entity, arguments.data(),
                    static_cast<uint32_t>(arguments.size()), specialization);
            }
            unsupported.resize(unsupported_before);
            if (inst != analysis_result::well_formed || !specialization)
                continue;
            if (entity_table[specialization].type.unqualified() !=
                ft.unqualified())
                continue;
        }
        if (template_index) {
            how = set_selection::unknown;
            why = "temp.func.order";
            return analysis_result::well_formed;
        }
        template_index = t;
        deduced.clear();
        for (const template_argument &a : arguments)
            deduced.append(a);
    }
    if (template_index)
        how = set_selection::one;
    return analysis_result::well_formed;
}

/*
 * [over.over]/1: "The function name can be preceded by the & operator";
 * /3: "if the name is a function template, template argument deduction is
 * done ([temp.deduct.funcaddr]), and if the argument deduction succeeds,
 * the resulting template argument list is used to generate a single
 * function template specialization, which is added to the set of selected
 * functions considered"; /2: when the name is a template-id, only the
 * specializations of the templates it names are selected (a non-template
 * function is none).  Each template's explicit template arguments
 * ([temp.arg.explicit]/2-6) then deduction from ft (template_candidates);
 * one specialization selected is the one named, none is ill-formed, and
 * several are chosen among by partial ordering (/5), not analysed.
 */
analysis_result semantic_analysis::template_id_for_target(SyntaxElement e,
                                                          qualified_type ft,
                                                          expression_meaning &m,
                                                          bool &handled)
{
    handled = false;
    auto name = without_parentheses(e);
    if (name.is(syntax_kind::unary_expression) && name.size() == 2 &&
        name[0].is(preprocessing_op_or_punc::AMPERSAND))
        name = without_parentheses(name[1]);
    SyntaxElement id = name;
    if (name.is(syntax_kind::qualified_id) && name.size() == 2 &&
        name[0].is(syntax_kind::nested_name_specifier))
        id = name[1];
    if (!id.is(syntax_kind::simple_template_id) ||
        !id.simple_template_id().template_name())
        return analysis_result::well_formed;
    if (depends_on_template_parameter(ft))
        return analysis_result::well_formed;
    token_index at = 0;
    template_ref found = 0;
    bool qualified = false;
    owned_array<template_argument> specified;
    size_t uses_before = name_uses.size();
    VTRY(parts, template_callee_parts(name, at, found, specified, qualified));
    name_uses.resize(uses_before);
    owned_array<SyntaxElement> written;
    owned_array<bool> expansion;
    SyntaxRef written_at = overloaded_written_at;
    for (SyntaxElement a : overloaded_written)
        written.append(a);
    for (bool x : overloaded_written_expansion)
        expansion.append(x);
    overloaded_written.clear();
    overloaded_written_expansion.clear();
    overloaded_written_at = 0;
    if (!found ||
        entity_table[function_templates[found].entity].nonstatic_member)
        return analysis_result::well_formed;
    /* [namespace.memdef]/3: a friend declaration is not found by an
       unqualified lookup, and an address names no argument for ADL */
    if (!qualified && function_templates[found].friend_declaration)
        return not_supported_because(id.index(), "namespace.memdef",
                                     "the address of a friend function "
                                     "template by unqualified template-id");
    handled = true;
    owned_array<template_ref> group;
    if (written_at)
        function_template_overloads(function_templates[found].name, group);
    else
        group.append(found);
    for (template_ref g : group)
        if (entity_table[function_templates[g].entity].nonstatic_member)
            return not_supported_because(
                id.index(), "over.over",
                "the address of a template-id whose overloads include a "
                "non-static member");
    owned_array<overload_candidate> candidates;
    owned_array<uint32_t> first;
    owned_array<template_argument> all;
    if (written_at) {
        VTRY_SET(parts, template_candidates(id.index(), group, {}, candidates,
                                            first, all, written, written_at,
                                            none_value, expansion, ft));
    } else {
        VTRY_SET(parts, template_candidates(id.index(), group, {}, candidates,
                                            first, all, none_value, 0,
                                            specified, none_value, ft));
    }
    if (candidates.empty())
        return ill_formed_at_token(at,
                                   "no specialization of the function "
                                   "templates named has the type of the "
                                   "target",
                                   "over.over");
    if (candidates.size() > 1)
        return not_supported_because(
            id.index(), "temp.func.order",
            "a template-id address matching several function templates");
    template_ref g = candidates[0].template_index;
    uint32_t begin = first[0];
    uint32_t count = static_cast<uint32_t>(all.size()) - begin;
    entity_index chosen = 0;
    VTRY_SET(parts, instantiate(id.index(), function_templates[g].entity,
                                all.data() + begin, count, chosen));
    overload_target_token = at;
    overload_target_choice = chosen;
    uses_before = name_uses.size();
    size_t expressions_before = expressions.size();
    parts = expression(e, m);
    overload_target_token = 0;
    overload_target_choice = 0;
    name_uses.resize(uses_before);
    /* (no claim: alone, without the target, a template-id of several
       templates or with arguments left to deduce may name another
       specialization or none) */
    bool alone = !written_at &&
                 specified.size() == function_templates[found].parameter_count;
    for (size_t i = expressions_before; !alone && i < expressions.size(); i++)
        expressions[i].placeable = false;
    return parts;
}

/*
 * [over.ics.scs]: an overload set converts to a parameter of function
 * pointer or function reference type when [over.over] finds one function
 * for it, by an Exact Match; to a parameter of another type (a class's
 * constructors take it by a conversion not analysed), not at all.
 */
semantic_analysis::conversion_sequence
semantic_analysis::overload_set_sequence(const expression_meaning &a,
                                         qualified_type parameter)
{
    conversion_sequence s;
    qualified_type ft;
    const struct type &p = type_table[parameter.unqualified()];
    if (p.kind == type::Kind::class_type ||
        depends_on_template_parameter(parameter)) {
        s.kind = conversion_sequence::form::unknown;
        if (p.kind == type::Kind::class_type)
            s.user_defined_if_viable = true;
        return s;
    }
    entity_index member_class = 0;
    /* [over.over]/1: "a reference being initialized" to a pointer or a
       pointer to member: the pointer the set's function gives is a
       temporary ([dcl.init.ref]/5.4), which a const lvalue reference or an
       rvalue reference binds (const Fn &: libc++'s pair) */
    bool to_pointer_reference = false;
    if ((p.kind == type::Kind::lvalue_reference ||
         p.kind == type::Kind::rvalue_reference) &&
        (is_pointer(p.operand) || is_member_pointer(p.operand)) &&
        function_target(p.operand, ft, member_class)) {
        if (p.kind == type::Kind::lvalue_reference &&
            p.operand.cv() != cv_const)
            return s;
        to_pointer_reference = true;
    }
    if (!to_pointer_reference &&
        !function_target(parameter, ft, member_class)) {
        /* [over.over]/1: the targets are functions, pointers to them and
           to members.  A reference to a pointer or to a class is not
           followed here; a reference to any other type (const E &) takes
           no function name, which has no type to convert */
        if (p.kind == type::Kind::lvalue_reference ||
            p.kind == type::Kind::rvalue_reference) {
            type::Kind referred = type_table[p.operand.unqualified()].kind;
            if (referred != type::Kind::fundamental &&
                referred != type::Kind::enumeration)
                s.kind = conversion_sequence::form::unknown;
            if (referred == type::Kind::class_type)
                s.user_defined_if_viable = true;
        }
        return s;
    }
    function_set set;
    if (!function_set_at(a.overload_name, set)) {
        s.kind = conversion_sequence::form::unknown;
        return s;
    }
    /* [expr.unary.op]/4: a pointer to member is formed only by a
       qualified name (&C::f); an unqualified one names no member pointer */
    if (!is_scope_operator_before(a.overload_name))
        member_class = 0;
    set_selection how = set_selection::none;
    entity_index function = 0;
    template_ref template_index;
    owned_array<template_argument> deduced;
    const char *why = "";
    analysis_result r = select_for_target(
        0, set, ft, how, function, template_index, deduced, why, member_class);
    if (r != analysis_result::well_formed || how == set_selection::unknown) {
        s.kind = conversion_sequence::form::unknown;
        return s;
    }
    if (how == set_selection::none)
        return s;
    /* [expr.unary.op]/3, [conv.mem]/2: &D::f is a pointer to member of the
       class that declares f, which converts to one of member_class only
       when that is the same or derived from it (&While::children to a
       parameter of Stmt::*: no conversion, the candidate not viable) */
    if (function && member_class && entity_table[function].nonstatic_member) {
        entity_index declaring = entity_table[function].enclosing;
        if (declaring != member_class &&
            entity_table[declaring].kind == entity::Kind::class_type &&
            entity_table[member_class].kind == entity::Kind::class_type &&
            !derived_from(member_class, declaring))
            return s;
    }
    s.kind = conversion_sequence::form::standard;
    s.target = parameter;
    if (function && differ_in_exceptions(entity_table[function].type, ft))
        s.identity = false;
    if (to_pointer_reference) {
        s.reference = true;
        s.binds_rvalue = true;
        s.rvalue_reference = p.kind == type::Kind::rvalue_reference;
    } else if (p.kind != type::Kind::pointer) {
        s.reference = true;
        s.function_lvalue = true;
        s.rvalue_reference = p.kind == type::Kind::rvalue_reference;
    }
    return s;
}

/*
 * [over.over]/1: "A use of a function name without arguments is resolved
 * to a function, a pointer to function, or a pointer to member function
 * for a specific function that is chosen from a set of selected functions
 * determined based on the target type required in the context": the
 * expression e initializing an object or reference of type target, its
 * overload set (if it names one, with or without &) narrowed to the
 * function select_for_target chooses for the target's function type; any
 * other expression analysed as it is.
 */
analysis_result semantic_analysis::target_expression(SyntaxElement e,
                                                     qualified_type target,
                                                     expression_meaning &m)
{
    qualified_type ft;
    entity_index member_class = 0;
    /* (a reference to a pointer or pointer to member: the pointer's
       target, overload_set_sequence) */
    const struct type &tr = type_table[target.unqualified()];
    if ((tr.kind == type::Kind::lvalue_reference ||
         tr.kind == type::Kind::rvalue_reference) &&
        (is_pointer(tr.operand) || is_member_pointer(tr.operand)))
        target = tr.operand;
    if (!function_target(target, ft, member_class))
        return expression(e, m);
    function_set set;
    if (!named_function_set(e, set)) {
        if (!member_class) {
            bool handled = false;
            VTRY(r, template_id_for_target(e, ft, m, handled));
            if (handled)
                return r;
        }
        /* a qualified name no plain-name chain finds (S<int>::f): analysed
           as it is, it is an overload set of its token (qualified_id) */
        size_t expressions_before = expressions.size();
        size_t uses_before = name_uses.size();
        VTRY(analysed, expression(e, m));
        if (!m.overload_name || !function_set_at(m.overload_name, set))
            return analysed;
        expressions.resize(expressions_before);
        name_uses.resize(uses_before);
        m = expression_meaning();
    }
    /* whether &f or f fits the target (&f initializes no reference) is
       the initialization's rules, of the function chosen */
    SyntaxRef at = current_declaration;
    if (without_parentheses(e).is_node())
        at = without_parentheses(e).index();
    set_selection how = set_selection::none;
    entity_index chosen = 0;
    template_ref template_index;
    owned_array<template_argument> deduced;
    const char *why = "";
    VTRY(r, select_for_target(at, set, ft, how, chosen, template_index, deduced,
                              why, member_class));
    if (how == set_selection::unknown)
        return not_supported_because(current_declaration, why,
                                     "an overload set whose selection for the "
                                     "target type cannot be decided");
    if (how == set_selection::none)
        return ill_formed_at_token(set.at,
                                   "no function of the overload set has the "
                                   "type of the target",
                                   "over.over");
    if (template_index) {
        VTRY_SET(r, instantiate(at, function_templates[template_index].entity,
                                deduced.data(),
                                static_cast<uint32_t>(deduced.size()), chosen));
    }
    /* [basic.def.odr]/4: the function chosen is odr-used (its node, an
       overload set's name, is no use of its own: semantic_node) */
    if (!unevaluated && entity_table[chosen].kind == entity::Kind::function) {
        if (!instantiation_depth &&
            !entity_table[chosen].details().member_needed_by)
            entity_table.set(entity_table[chosen],
                             &entity_details::member_needed_by,
                             current_declaration);
        mark_needed(chosen);
    }
    /* the name is analysed as the function chosen (id_expression) */
    overload_target_token = set.at;
    overload_target_choice = chosen;
    size_t uses_before = name_uses.size();
    r = expression(e, m);
    overload_target_token = 0;
    overload_target_choice = 0;
    if (template_index)
        name_uses.resize(uses_before);
    return r;
}

} // namespace cplusplus
