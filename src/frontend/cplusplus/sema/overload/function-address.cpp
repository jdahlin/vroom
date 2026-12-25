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
    while (
        e.is(SyntaxKind::PrimaryExpression) && e.size() == 3 &&
        first_element(e.elements()).is(PreprocessingOpOrPunc::LeftParenthesis))
        e = first_element(e.elements(1));
    return e;
}

} // namespace

bool SemanticAnalysis::function_set_at(TokenIndex at, FunctionSet &out)
{
    /* (the name of N::f, the one qualified form named_function_set takes:
       an argument's overload set is kept as its name's token) */
    if (is_scope_operator_before(at)) {
        for (size_t i = overload_qualifiers.size(); i-- > 0;)
            if (overload_qualifiers[i].at == at)
                return scoped_function_set(
                    declared_or_none(index_of(overload_qualifiers[i].scope)),
                    at, out);
        /* (A::B::f: the names before it, outermost first) */
        std::array<TokenIndex, 8> names;
        size_t count = 0;
        TokenIndex q = at;
        while (is_scope_operator_before(q) &&
               tokens[q - 2].kind == TokenKind::Identifier) {
            if (count == 8)
                return false;
            names[count++] = q - 2;
            q = q - 2;
        }
        if (!count)
            return false;
        for (size_t i = 0; i < count / 2; i++) {
            TokenIndex x = names[i];
            names[i] = names[count - 1 - i];
            names[count - 1 - i] = x;
        }
        return qualifier_chain_function_set(names.data(), count, at, out);
    }
    out.at = at;
    OwnedArray<sema::Declared> declared;
    LookupResult found = with_value(collected_names, declared, [&] {
        return lookup_unqualified(tokens.identifier(at), LookupFilter::Any);
    });
    if (found.ambiguous)
        return false;
    /* [namespace.udir]/6: functions of several namespaces (nominated by
       using-directives) are one overload set; those declared after the
       template being instantiated are told apart only for a call */
    if (!lookup_horizon && functions_of_several_namespaces(found, declared)) {
        for (sema::Declared d : declared)
            overload_set(function_or_none(d), out.functions);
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
        OwnedArray<TemplateRef> visible;
        for (TemplateRef t : out.templates)
            if (!function_templates[t].friend_declaration)
                visible.append(t);
        out.templates = static_cast<OwnedArray<TemplateRef> &&>(visible);
        inline_set_functions(found.unknown_entity.value(), out.functions);
        if (found.entity)
            overload_set(function_or_none(index_of(found.entity)),
                         out.functions);
        /* [namespace.udir]/6: the functions of the name in the scope and in
           a namespace a using-directive nominates stand beside a template
           of the other (lookup leaves none in found when one is unknown) */
        for (sema::Declared d : declared)
            if (entity_table[d].kind == Entity::Kind::Function)
                overload_set(function_or_none(d), out.functions);
        return true;
    }
    if (!found.entity)
        return false;
    const Entity &first = entity_table[found.entity];
    if (first.kind != Entity::Kind::Function || !first.details().next_overload)
        return false;
    overload_set(function_or_none(index_of(found.entity)), out.functions);
    return true;
}

/* [expr.prim.id.qual]: ::f or ::operator new[], the global namespace
   (entity 0) nominated by a nested-name-specifier of the one `::` */
bool SemanticAnalysis::global_function_set(SyntaxElement id, FunctionSet &out)
{
    if (id.is_identifier())
        return scoped_function_set({}, id.token(), out);
    auto function = id.operator_function_id();
    if (!function || (function.size() != 2 && function.size() != 4) ||
        !function.symbol().is(StandardKeyword::New, StandardKeyword::Delete))
        return false;
    /* (named as operator_function_id names it, for id_expression) */
    bool is_new = function.symbol().is(StandardKeyword::New);
    bool array = function.is_array_form();
    AllocationFunction kind = AllocationFunction::Delete;
    if (is_new && array)
        kind = AllocationFunction::NewArray;
    else if (is_new)
        kind = AllocationFunction::New;
    else if (array)
        kind = AllocationFunction::DeleteArray;
    TokenIndex keyword = function.operator_keyword().token();
    tokens.name_token(keyword, allocation_function_name(kind));
    return scoped_function_set({}, keyword, out);
}

bool SemanticAnalysis::named_function_set(SyntaxElement e, FunctionSet &out)
{
    auto name = without_parentheses(e);
    if (name.is(SyntaxKind::UnaryExpression) && name.size() == 2 &&
        first_element(name.elements()).is(PreprocessingOpOrPunc::Ampersand))
        name = without_parentheses(last_element(name.elements()));
    if (name.is_identifier())
        return function_set_at(name.token(), out);
    if (name.is(SyntaxKind::QualifiedId) && name.size() == 2 &&
        first_element(name.elements()).is(SyntaxKind::NestedNameSpecifier) &&
        first_element(name.elements()).size() == 1)
        return global_function_set(last_element(name.elements()), out);
    if (name.is(SyntaxKind::QualifiedId) && name.size() == 2 &&
        first_element(name.elements()).is(SyntaxKind::NestedNameSpecifier) &&
        last_element(name.elements()).is_identifier()) {
        /* C::f or N::f: simple nested-name-specifier naming a class or
           namespace */
        SyntaxElement qual = first_element(name.elements());
        if (qual.size() == 2 && first_element(qual.elements()).is_identifier())
            return qualified_function_set(
                first_element(qual.elements()).token(),
                last_element(name.elements()).token(), out);
        /* A::B::f: each name looked up in the scope the ones before it
           nominate ([basic.lookup.qual]/1), plain names only */
        std::array<TokenIndex, 8> names;
        size_t count = 0;
        for (auto part : NestedNameSpecifier(qual).parts()) {
            if (!part.name.is_identifier() || !part.scoped ||
                part.has_template || count == 8)
                return false;
            names[count++] = part.name.token();
        }
        return qualifier_chain_function_set(
            names.data(), count, last_element(name.elements()).token(), out);
    }
    return false;
}

/* [basic.lookup.argdep]/2: "If an argument is the name or address of an
   overload set, its associated entities and namespaces are the union of
   those associated with each of the members of the set ... if the name
   is a template-id, its associated entities also include ... those
   associated with its type template arguments" (a type whose entities
   analysis cannot follow adds nothing) */
bool SemanticAnalysis::template_id_argument_types(
    SyntaxElement e, OwnedArray<QualifiedType> &types, TokenIndex &at,
    bool &one_specialization)
{
    one_specialization = false;
    auto name = without_parentheses(e);
    if (name.is(SyntaxKind::UnaryExpression) && name.size() == 2 &&
        first_element(name.elements()).is(PreprocessingOpOrPunc::Ampersand))
        name = without_parentheses(last_element(name.elements()));
    SyntaxElement id = name;
    if (name.is(SyntaxKind::QualifiedId) && name.size() == 2 &&
        first_element(name.elements()).is(SyntaxKind::NestedNameSpecifier))
        id = last_element(name.elements());
    if (!id.is(SyntaxKind::SimpleTemplateId) ||
        !id.simple_template_id().template_name())
        return false;
    TemplateRef found{};
    bool qualified = false;
    OwnedArray<TemplateArgument> specified;
    size_t uses_before = name_uses.size();
    AnalysisResult parts =
        template_callee_parts(name, at, found, specified, qualified);
    name_uses.resize(uses_before);
    overloaded_written.clear();
    overloaded_written_expansion.clear();
    overloaded_written_at = {};
    if (parts != AnalysisResult::WellFormed || !found)
        return false;
    OwnedArray<TemplateRef> group;
    function_template_overloads(
        declared_or_none(function_templates[found].name), group);
    if (group.empty())
        group.append(found);
    /* (one template whose parameters are all given, none a pack: the
       template-id names one specialization, [temp.arg.explicit]/4) */
    if (group.size() == 1) {
        const FunctionTemplate &t = function_templates[group[0]];
        bool pack = false;
        for (Optional<sema::Declared> p : template_parameters_of(t))
            if (template_parameter_entity_is_pack(p.value()))
                pack = true;
        one_specialization = !pack && specified.size() == t.parameter_count;
    }
    auto add = [&](QualifiedType t) {
        OwnedArray<sema::Class> classes;
        OwnedArray<sema::Scope> namespaces;
        if (associated_with(t, classes, namespaces, false))
            types.append(t);
    };
    for (TemplateRef g : group)
        add(entity_table[function_templates[g].entity].type);
    for (const TemplateArgument &a : specified)
        if (a.kind == TemplateArgument::KindT::Type)
            add(a.type);
    return true;
}

bool SemanticAnalysis::is_scope_operator_before(TokenIndex at) const
{
    return at.index() >= 2 &&
           tokens[at - 1].kind == TokenKind::OperatorOrPunctuator &&
           preprocessing_op_or_punc_primary(tokens[at - 1].op_or_punc) ==
               PreprocessingOpOrPunc::ColonColon;
}

bool SemanticAnalysis::qualifier_chain_function_set(const TokenIndex *names,
                                                    size_t count, TokenIndex at,
                                                    FunctionSet &out)
{
    sema::Scope scope = global_scope();
    for (size_t i = 0; i < count; i++) {
        uint32_t name = tokens.identifier(names[i]);
        LookupResult found = lookup_unqualified(name, LookupFilter::Any);
        if (i)
            found = lookup_qualified(scope, name, LookupFilter::Any);
        if (!found.entity || found.ambiguous || found.unknown)
            return false;
        scope = scope_at(named_scope(found.entity.value()).index());
        if (!is_class_entity(scope) && !scope.namespace_scope())
            return false;
    }
    return scoped_function_set(declared_or_none(scope), at, out);
}

/* [basic.lookup.qual]/1: the scope a nested-name-specifier's name
   nominates: a class or namespace, or the class a typedef-name (an alias, a
   template parameter bound to a class in an instantiation: V8's
   static_cast<Sig>(&T::Process)) denotes */
sema::Declared SemanticAnalysis::named_scope(sema::Declared e) const
{
    if (entity_table[e].kind != Entity::Kind::TypedefName)
        return e;
    const struct Type &t = type_table[entity_table[e].type.unqualified()];
    if (t.kind == Type::Kind::ClassType && is_class_entity(t.entity))
        return declared_of(t.entity);
    return e;
}

bool SemanticAnalysis::qualified_function_set(TokenIndex qualifier,
                                              TokenIndex at, FunctionSet &out)
{
    LookupResult scope =
        lookup_unqualified(tokens.identifier(qualifier), LookupFilter::Any);
    if (!scope.entity || scope.ambiguous || scope.unknown)
        return false;
    return scoped_function_set(named_scope(scope.entity.value()), at, out);
}

bool SemanticAnalysis::scoped_function_set(Optional<sema::Declared> c_declared,
                                           TokenIndex at, FunctionSet &out)
{
    if (!is_class_entity(index_of(c_declared)) && !is_namespace(c_declared))
        return false;
    LookupResult found =
        lookup_qualified(scope_at(index_of(c_declared)), tokens.identifier(at),
                         LookupFilter::Any);
    if (found.ambiguous)
        return false;
    out.at = at;
    if (found.unknown) {
        /* Lookup can be inconclusive without a held declaration. */
        if (!found.unknown_entity)
            return false;
        if (!function_template_of(found.unknown_entity) &&
            !member_function_template_of(found.unknown_entity.value()))
            return false;
        function_template_overloads(found.unknown_entity, out.templates);
        inline_set_functions(found.unknown_entity.value(), out.functions);
        if (found.entity)
            overload_set(function_or_none(index_of(found.entity)),
                         out.functions);
        return !out.templates.empty() || !out.functions.empty();
    }
    if (!found.entity)
        return false;
    const Entity &first = entity_table[found.entity];
    if (first.kind != Entity::Kind::Function)
        return false;
    if (!first.details().next_overload && !first.details().member_templates)
        return false;
    overload_set(function_or_none(index_of(found.entity)), out.functions);
    if (first.details().member_templates)
        function_template_overloads(
            declared_or_none(first.details().member_templates), out.templates);
    return true;
}

bool SemanticAnalysis::overload_set_operand(SyntaxElement e,
                                            ExpressionMeaning &m)
{
    FunctionSet set;
    if (!named_function_set(e, set))
        return false;
    m = ExpressionMeaning();
    m.overload_name = set.at;
    return true;
}

bool SemanticAnalysis::function_target(
    QualifiedType target, QualifiedType &ft,
    Optional<Optional<sema::Class> &> member_class)
{
    if (member_class)
        member_class.value() = {};
    ft = target;
    const struct Type &t = type_table[target.unqualified()];
    if (t.kind == Type::Kind::Pointer ||
        t.kind == Type::Kind::LvalueReference ||
        t.kind == Type::Kind::RvalueReference) {
        ft = t.operand;
    } else if (t.kind == Type::Kind::PointerToMember) {
        ft = t.operand;
        if (member_class)
            member_class.value() = class_or_none(t.entity);
    }
    return type_table[ft.unqualified()].kind == Type::Kind::Function;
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
AnalysisResult SemanticAnalysis::select_for_target(
    SyntaxRef at, const FunctionSet &set, QualifiedType ft, SetSelection &how,
    Optional<sema::Declared> &function, TemplateRef &template_index,
    OwnedArray<TemplateArgument> &deduced, const char *&why,
    Optional<sema::Class> member_class)
{
    how = SetSelection::None;
    function = {};
    template_index = {};
    why = "over.over";
    if (depends_on_template_parameter(ft)) {
        how = SetSelection::Unknown;
        why = "temp.dep";
        return AnalysisResult::WellFormed;
    }
    bool close = false;
    /* [over.over]/3 (a pointer to member function): a member function's
       cv-qualifier-seq is kept in the entity, not in its type, so the target
       is compared without the one it has, and the member must have it */
    QualifiedType member_target = ft;
    const struct Type &target_type = type_table[ft.unqualified()];
    bool member_cv_target =
        member_class && target_type.function_ref == RefQualifier::None;
    if (member_cv_target)
        member_target = QualifiedType::make(
            type_table.function_qualified(ft.unqualified(), cv_none,
                                          RefQualifier::None),
            ft.cv());
    for (sema::Function f : set.functions) {
        const Entity &x = entity_table[f];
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
        QualifiedType wanted_type = ft;
        if (member_cv_target)
            wanted_type = member_target;
        bool compatible = type_table[x.type.unqualified()].non_throwing &&
                          differ_in_exceptions(x.type, wanted_type);
        if (x.type.unqualified() == wanted_type.unqualified() || compatible) {
            if (function) {
                how = SetSelection::Unknown;
                return AnalysisResult::WellFormed;
            }
            function = declared_or_none(f);
        } else if (same_parameters(type_table, x.type.unqualified(),
                                   wanted_type.unqualified())) {
            /* An exception specification that differs, or a return type
               still to deduce; another return type is no match */
            QualifiedType returned = type_table[x.type.unqualified()].operand;
            if (returned == type_table[wanted_type.unqualified()].operand ||
                contains_placeholder(returned))
                close = true;
        }
    }
    if (function) {
        how = SetSelection::One;
        return AnalysisResult::WellFormed;
    }
    if (close) {
        how = SetSelection::Unknown;
        return AnalysisResult::WellFormed;
    }
    /* the templates whose specialization has the target's type, their
       arguments one after another in all_arguments from offsets[i] */
    OwnedArray<TemplateRef> matched;
    OwnedArray<uint32_t> offsets;
    OwnedArray<TemplateArgument> all_arguments;
    for (TemplateRef t : set.templates) {
        const Entity &te = entity_table[function_templates[t].entity];
        if (member_class) {
            if (!te.nonstatic_member)
                continue;
        } else if (!is_namespace(declared_or_none(te.enclosing)) &&
                   te.nonstatic_member) {
            how = SetSelection::Unknown;
            return AnalysisResult::WellFormed;
        }
        OwnedArray<TemplateArgument> arguments;
        bool failed = false;
        QualifiedType target = ft;
        const struct Type &tf = type_table[ft.unqualified()];
        if (member_class && tf.function_cv &&
            tf.function_ref == RefQualifier::None) {
            /* [over.over]/3 (a pointer to member function): the template's
               member function has the target's cv-qualifier-seq, kept in
               the entity, not in its type */
            if ((te.member_cv & (cv_const | cv_volatile)) != tf.function_cv)
                continue;
            target = QualifiedType::make(
                type_table.function_qualified(ft.unqualified(), cv_none,
                                              RefQualifier::None),
                ft.cv());
        } else if (member_class && te.member_cv.any(cv_const | cv_volatile))
            continue;
        /* [over.over]/2 with [conv.fctptr]: a noexcept template's
           specialization converts to a target that may throw, so deduce
           against the target made non-throwing */
        const struct Type wanted = type_table[target.unqualified()];
        if (type_table[te.type.unqualified()].non_throwing &&
            !wanted.non_throwing) {
            target = QualifiedType::make(
                type_table.function_non_throwing(target.unqualified(), true),
                target.cv());
        }
        bool placeholder_return = false;
        {
            ScopedValue<bool> funcaddr(matching_funcaddr, true);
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
        /* (the other parts are deduced; an exception specification takes
           no part, and only the selected one's is instantiated,
           [except.spec]/13) */
        bool return_type_compared =
            !placeholder_return &&
            names_unknown_specialization(
                entity_table[function_templates[t].entity].type);
        if (return_type_compared) {
            Optional<sema::Declared> specialization;
            size_t unsupported_before = unsupported.size();
            AnalysisResult inst = AnalysisResult::WellFormed;
            {
                DiagnosticsSuppressedIf hush(diagnostics, true);
                inst = instantiate(
                    at, template_name_of(function_templates[t].entity),
                    arguments.data(), arguments.size(), specialization);
            }
            unsupported.resize(unsupported_before);
            if (inst == AnalysisResult::IllFormed)
                continue;
            if (inst == AnalysisResult::WellFormed && specialization &&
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
            Optional<sema::Declared> specialization;
            size_t unsupported_before = unsupported.size();
            AnalysisResult inst = AnalysisResult::WellFormed;
            {
                DiagnosticsSuppressedIf hush(diagnostics, true);
                inst = instantiate(
                    at, template_name_of(function_templates[t].entity),
                    arguments.data(), arguments.size(), specialization);
            }
            unsupported.resize(unsupported_before);
            if (inst != AnalysisResult::WellFormed || !specialization)
                continue;
            if (entity_table[specialization].type.unqualified() !=
                ft.unqualified())
                continue;
        }
        matched.append(t);
        offsets.append(all_arguments.size());
        for (const TemplateArgument &a : arguments)
            all_arguments.append(a);
    }
    /* [over.over]/5: "any given function template specialization F1 is
       eliminated if the set contains a second function template
       specialization whose function template is more specialized than the
       function template of F1 according to the partial ordering rules of
       [temp.func.order]": the one more specialized than every other is
       selected; none such (or an order not known) is not decided */
    size_t best = matched.size();
    bool order_unknown = false;
    for (size_t i = 0; i < matched.size() && best == matched.size(); i++) {
        bool beats_all = true;
        for (size_t j = 0; j < matched.size() && beats_all; j++) {
            if (i == j)
                continue;
            bool unknown = false;
            int order = function_template_order(matched[i], matched[j], 0,
                                                unknown, false, false,
                                                OrderingContext::FunctionType);
            if (unknown)
                order_unknown = true;
            if (unknown || order <= 0)
                beats_all = false;
        }
        if (beats_all)
            best = i;
    }
    /* every order known and none more specialized than the others:
       [over.over]/5 leaves several, and the address is ambiguous */
    if (matched.size() > 1 && best == matched.size()) {
        how = SetSelection::Ambiguous;
        if (order_unknown)
            how = SetSelection::Unknown;
        why = "temp.func.order";
        return AnalysisResult::WellFormed;
    }
    if (matched.empty())
        return AnalysisResult::WellFormed;
    if (matched.size() == 1)
        best = 0;
    template_index = matched[best];
    deduced.clear();
    size_t end = all_arguments.size();
    if (best + 1 < offsets.size())
        end = offsets[best + 1];
    for (size_t k = offsets[best]; k < end; k++)
        deduced.append(all_arguments[k]);
    how = SetSelection::One;
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::template_id_for_target(SyntaxElement e,
                                                        QualifiedType ft,
                                                        ExpressionMeaning &m,
                                                        bool &handled)
{
    handled = false;
    auto name = without_parentheses(e);
    if (name.is(SyntaxKind::UnaryExpression) && name.size() == 2 &&
        first_element(name.elements()).is(PreprocessingOpOrPunc::Ampersand))
        name = without_parentheses(last_element(name.elements()));
    SyntaxElement id = name;
    if (name.is(SyntaxKind::QualifiedId) && name.size() == 2 &&
        first_element(name.elements()).is(SyntaxKind::NestedNameSpecifier))
        id = last_element(name.elements());
    if (!id.is(SyntaxKind::SimpleTemplateId) ||
        !id.simple_template_id().template_name())
        return AnalysisResult::WellFormed;
    if (depends_on_template_parameter(ft))
        return AnalysisResult::WellFormed;
    TokenIndex at = 0;
    TemplateRef found = 0;
    bool qualified = false;
    OwnedArray<TemplateArgument> specified;
    size_t uses_before = name_uses.size();
    VTRY(parts, template_callee_parts(name, at, found, specified, qualified));
    name_uses.resize(uses_before);
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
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
        return AnalysisResult::WellFormed;
    /* [namespace.memdef]/3: a friend declaration is not found by an
       unqualified lookup, and an address names no argument for ADL */
    if (!qualified && function_templates[found].friend_declaration)
        return not_supported_because(id, "namespace.memdef",
                                     "the address of a friend function "
                                     "template by unqualified template-id");
    handled = true;
    OwnedArray<TemplateRef> group;
    if (written_at)
        function_template_overloads(
            declared_or_none(function_templates[found].name), group);
    else
        group.append(found);
    for (TemplateRef g : group)
        if (entity_table[function_templates[g].entity].nonstatic_member)
            return not_supported_because(
                id, "over.over",
                "the address of a template-id whose overloads include a "
                "non-static member");
    OwnedArray<OverloadCandidate> candidates;
    OwnedArray<uint32_t> first;
    OwnedArray<TemplateArgument> all;
    if (written_at) {
        VTRY_SET(parts, template_candidates(id, group, {}, candidates, first,
                                            all, written, written_at,
                                            none_value, expansion, ft));
    } else {
        VTRY_SET(parts,
                 template_candidates(id, group, {}, candidates, first, all,
                                     none_value, 0, specified, none_value, ft));
    }
    if (candidates.empty())
        return ill_formed_at_token(at,
                                   "no specialization of the function "
                                   "templates named has the type of the "
                                   "target",
                                   "over.over");
    if (candidates.size() > 1)
        return not_supported_because(
            id, "temp.func.order",
            "a template-id address matching several function templates");
    TemplateRef g = candidates[0].template_index;
    uint32_t begin = first[0];
    uint32_t count = all.size() - begin;
    Optional<sema::Declared> chosen;
    VTRY_SET(parts,
             instantiate(id, template_name_of(function_templates[g].entity),
                         all.data() + begin, count, chosen));
    overload_target_token = at;
    overload_target_choice = index_of(chosen);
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
 * for it, by an Exact Match; to one of class type by a converting
 * constructor that takes such a parameter ([over.ics.user]), where
 * user_defined conversions are considered; to another, not at all.
 */
SemanticAnalysis::ConversionSequence SemanticAnalysis::overload_set_sequence(
    const ExpressionMeaning &a, QualifiedType parameter, bool user_defined)
{
    ConversionSequence s;
    QualifiedType ft;
    const struct Type p = type_table[parameter.unqualified()];
    if (depends_on_template_parameter(parameter)) {
        s.kind = ConversionSequence::Form::Unknown;
        return s;
    }
    if (type_table[referenced_type(parameter).unqualified()].kind ==
        Type::Kind::ClassType) {
        if (user_defined)
            return user_defined_conversion(a, parameter, false);
        return s;
    }
    Optional<sema::Class> member_class;
    /* [over.over]/1: "a reference being initialized" to a pointer or a
       pointer to member: the pointer the set's function gives is a
       temporary ([dcl.init.ref]/5.4), which a const lvalue reference or an
       rvalue reference binds (const Fn &: libc++'s pair) */
    bool to_pointer_reference = false;
    if ((p.kind == Type::Kind::LvalueReference ||
         p.kind == Type::Kind::RvalueReference) &&
        (is_pointer(p.operand) || is_member_pointer(p.operand)) &&
        function_target(p.operand, ft, member_class)) {
        if (p.kind == Type::Kind::LvalueReference && p.operand.cv() != cv_const)
            return s;
        to_pointer_reference = true;
    }
    if (!to_pointer_reference &&
        !function_target(parameter, ft, member_class)) {
        /* [over.over]/1: the targets are functions, pointers to them and
           to members.  A reference to a pointer or to a class is not
           followed here; a reference to any other type (const E &) takes
           no function name, which has no type to convert */
        if (p.kind == Type::Kind::LvalueReference ||
            p.kind == Type::Kind::RvalueReference) {
            Type::Kind referred = type_table[p.operand.unqualified()].kind;
            if (referred != Type::Kind::Fundamental &&
                referred != Type::Kind::Enumeration)
                s.kind = ConversionSequence::Form::Unknown;
        }
        return s;
    }
    FunctionSet set;
    if (!function_set_at(a.overload_name, set)) {
        s.kind = ConversionSequence::Form::Unknown;
        return s;
    }
    /* [expr.unary.op]/4: a pointer to member is formed only by a
       qualified name (&C::f); an unqualified one names no member pointer */
    if (!is_scope_operator_before(a.overload_name))
        member_class = {};
    SetSelection how = SetSelection::None;
    Optional<sema::Declared> function;
    TemplateRef template_index;
    OwnedArray<TemplateArgument> deduced;
    const char *why = "";
    AnalysisResult r = select_for_target(
        0, set, ft, how, function, template_index, deduced, why, member_class);
    if (r != AnalysisResult::WellFormed || how == SetSelection::Unknown ||
        how == SetSelection::Ambiguous) {
        s.kind = ConversionSequence::Form::Unknown;
        return s;
    }
    if (how == SetSelection::None)
        return s;
    /* [expr.unary.op]/3, [conv.mem]/2: &D::f is a pointer to member of the
       class that declares f, which converts to one of member_class only
       when that is the same or derived from it (&While::children to a
       parameter of Stmt::*: no conversion, the candidate not viable) */
    if (function && member_class && entity_table[function].nonstatic_member) {
        const sema::Class declaring =
            entity_table[function].enclosing.to_class();
        if (declaring != member_class.value() &&
            entity_table[declaring].kind == Entity::Kind::ClassType &&
            entity_table[member_class.value()].kind ==
                Entity::Kind::ClassType &&
            !derived_from(member_class.value(), declaring))
            return s;
    }
    s.kind = ConversionSequence::Form::Standard;
    s.target = parameter;
    if (function && differ_in_exceptions(entity_table[function].type, ft))
        s.identity = false;
    if (to_pointer_reference) {
        s.reference = true;
        s.binds_rvalue = true;
        s.rvalue_reference = p.kind == Type::Kind::RvalueReference;
    } else if (p.kind != Type::Kind::Pointer) {
        s.reference = true;
        s.function_lvalue = true;
        s.rvalue_reference = p.kind == Type::Kind::RvalueReference;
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
AnalysisResult SemanticAnalysis::target_expression(SyntaxElement e,
                                                   QualifiedType target,
                                                   ExpressionMeaning &m)
{
    QualifiedType ft;
    Optional<sema::Class> member_class;
    /* (a reference to a pointer or pointer to member: the pointer's
       target, overload_set_sequence) */
    const struct Type &tr = type_table[target.unqualified()];
    if ((tr.kind == Type::Kind::LvalueReference ||
         tr.kind == Type::Kind::RvalueReference) &&
        (is_pointer(tr.operand) || is_member_pointer(tr.operand)))
        target = tr.operand;
    if (function_target(target, ft, member_class))
        return function_target_expression(e, ft, member_class, m);
    if (type_table[referenced_type(target).unqualified()].kind ==
        Type::Kind::ClassType) {
        const QualifiedType parameter = converting_function_type(e, target);
        if (parameter.unqualified())
            return target_expression(e, parameter, m);
    }
    return expression(e, m);
}

/* [over.match.copy]: where e names an overload set and initializes an object
   of the class type target: the parameter type of the converting constructor
   that takes a function of the set; no type when there is none */
QualifiedType SemanticAnalysis::converting_function_type(SyntaxElement e,
                                                         QualifiedType target)
{
    FunctionSet set;
    if (!named_function_set(e, set))
        return {};
    ExpressionMeaning named;
    named.overload_name = set.at;
    const ConversionSequence s = user_defined_conversion(named, target, false);
    if (s.kind != ConversionSequence::Form::UserDefined || s.ambiguous)
        return {};
    return type_table.parameters(
        entity_table[s.function].type.unqualified())[0];
}

/* target_expression for a target that is, or points to, the function type ft
   (a member of member_class) */
AnalysisResult
SemanticAnalysis::function_target_expression(SyntaxElement e, QualifiedType ft,
                                             Optional<sema::Class> member_class,
                                             ExpressionMeaning &m)
{
    FunctionSet set;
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
        m = ExpressionMeaning();
    }
    /* whether &f or f fits the target (&f initializes no reference) is
       the initialization's rules, of the function chosen */
    SyntaxRef at = current_declaration;
    if (without_parentheses(e).is_node())
        at = without_parentheses(e);
    SetSelection how = SetSelection::None;
    Optional<sema::Declared> chosen;
    TemplateRef template_index;
    OwnedArray<TemplateArgument> deduced;
    const char *why = "";
    VTRY(r, select_for_target(at, set, ft, how, chosen, template_index, deduced,
                              why, member_class));
    if (how == SetSelection::Ambiguous)
        return ill_formed_at_token(set.at,
                                   "several function template "
                                   "specializations of the overload set have "
                                   "the target's type, none of a template "
                                   "more specialized than the others",
                                   "over.over");
    if (how == SetSelection::Unknown)
        return not_supported_because(current_declaration, why,
                                     "an overload set whose selection for the "
                                     "target type cannot be decided");
    if (how == SetSelection::None)
        return ill_formed_at_token(set.at,
                                   "no function of the overload set has the "
                                   "type of the target",
                                   "over.over");
    if (template_index) {
        VTRY_SET(r, instantiate(at,
                                template_name_of(
                                    function_templates[template_index].entity),
                                deduced.data(), deduced.size(), chosen));
    }
    /* [basic.def.odr]/4: the function chosen is odr-used (its node, an
       overload set's name, is no use of its own: semantic_node) */
    if (!unevaluated && entity_table[chosen].kind == Entity::Kind::Function) {
        if (!instantiation_depth && !entity_table[chosen].member_needed_by)
            entity_table[chosen].member_needed_by = current_declaration;
        mark_needed(function_or_variable_of(index_of(chosen)));
    }
    /* the name is analysed as the function chosen (id_expression) */
    overload_target_token = set.at;
    overload_target_choice = index_of(chosen);
    size_t uses_before = name_uses.size();
    r = expression(e, m);
    overload_target_token = 0;
    overload_target_choice = 0;
    if (template_index)
        name_uses.resize(uses_before);
    return r;
}

} // namespace cplusplus
