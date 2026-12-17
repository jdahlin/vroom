/*
 * operator-candidates.cpp: [over.match.oper] Operators in expressions.
 *
 * [over.match.oper]/1: "If no operand of an operator in an expression has a
 * type that is a class or an enumeration, the operator is assumed to be a
 * built-in operator and interpreted according to [expr.compound]."  /2: "If
 * either operand has a type that is a class or an enumeration, a
 * user-defined operator function might be declared that implements this
 * operator or a user-defined conversion can be necessary to convert the
 * operand to a type that is appropriate for a built-in operator.  In this
 * case, overload resolution is used to determine which operator function or
 * built-in operator is to be invoked to implement the operator."
 *
 * The built-in candidates ([over.built]) are builtin-candidates.cpp's.
 * C++20's rewritten candidates (/3.4) are those of operator== and
 * operator<=>; a rewritten x @ y is (x <=> y) @ 0 of a three-way
 * comparison whose result is of arithmetic type (<compare>'s types are not
 * analysed).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/* whether class c may convert to a built-in candidate's parameter type:
   [over.built] has no class-typed parameters, and a conversion function to
   a class type ([over.best.ics]/4: no second user-defined conversion)
   never makes one viable, a base class's included.  A template conversion
   function is not analysed: assumed to convert.  An explicit conversion
   function ([class.conv.fct]/2) is no implicit conversion of a built-in
   candidate's parameter ([over.best.ics]), unless explicit_counts */
bool SemanticAnalysis::converts_to_non_class(sema::Class c,
                                             bool explicit_counts)
{
    if (entity_table[c].kind != Entity::Kind::ClassType)
        return true;
    /* [class.conv.fct]/1, [class.member.lookup]: the conversion functions of
       a base class are the derived class's; each base's are looked at the
       same way (a derived class's function that hides a base's of the same
       type is not told apart: assumed to convert) */
    for (sema::Base base_index : c.bases(*this))
        if (converts_to_non_class(class_of(base_index.cls(*this)),
                                  explicit_counts))
            return true;
    for (EntityIndex overload : overloads_of(own_conversion_functions(c))) {
        if (!entity_table[overload].conversion_function) {
            if (explicit_counts || !member_function_template_of(overload) ||
                implicit_conversion_template(declared_of(overload)))
                return true;
            continue;
        }
        if (entity_table[overload].explicit_ && !explicit_counts)
            continue;
        QualifiedType to =
            conversion_function_result(function_of(overload)).type;
        if (type_table[to.unqualified()].kind != Type::Kind::ClassType)
            return true;
    }
    /* (a template beside a plain conversion function is not among its
       overloads) */
    OwnedArray<EntityIndex> functions, templates;
    if (!visible_conversion_functions(c, functions, templates))
        return true;
    for (EntityIndex held : templates)
        if (explicit_counts || implicit_conversion_template(declared_of(held)))
            return true;
    return false;
}

/* whether an unqualified lookup is unknown only because it found functions
   of several namespaces (declared: what it collected) */
bool SemanticAnalysis::functions_of_several_namespaces(
    const LookupResult &found, const OwnedArray<EntityIndex> &declared) const
{
    if (!found.unknown || found.ambiguous || found.unknown_entity ||
        declared.empty())
        return false;
    bool apart = false;
    for (EntityIndex d : declared) {
        if (entity_table[d].kind != Entity::Kind::Function ||
            !is_namespace(declared_or_none(entity_table[d].enclosing)))
            return false;
        apart = apart || entity_table[d].enclosing !=
                             entity_table[declared[0]].enclosing;
    }
    return apart;
}

AnalysisResult
SemanticAnalysis::overloaded_operator(SyntaxRef n, TokenIndex at,
                                      PreprocessingOpOrPunc op, bool postfix,
                                      const OwnedArray<SyntaxElement> &syntax,
                                      OwnedArray<ExpressionMeaning> &operands,
                                      bool &handled, ExpressionMeaning &m)
{
    handled = false;
    bool any_class = false, any_enumeration = false;
    for (const ExpressionMeaning &e : operands) {
        Type::Kind k = type_table[e.type.unqualified()].kind;
        if (k == Type::Kind::ClassType)
            any_class = true;
        if (k == Type::Kind::Enumeration)
            any_enumeration = true;
    }
    if (!any_class && !any_enumeration)
        return AnalysisResult::WellFormed;
    /* ([impl.clang] clang reports "exceeded maximum depth" for a default
       template argument whose operator needs the template's own candidates:
       SemaTemplate/stack-exhaustion.cpp) */
    if (overloaded_operator_depth >= 64)
        return not_supported_because(
            n, "over.match.oper",
            "overloaded operators nested 64 deep or more in their candidates");
    struct DepthGuard {
        unsigned &depth;
        explicit DepthGuard(unsigned &d) : depth(d)
        {
            depth++;
        }
        ~DepthGuard()
        {
            depth--;
        }
    } guard(overloaded_operator_depth);
    /* [temp.inst]/2: the members the candidates come from: a specialization
       named only is defined here */
    /* ([over.call.object]/1: a call's candidates are the object's class's
       function call operators and surrogates, none from the arguments'
       classes, which stay incomplete: overload-call.cpp's
       c(make<int()>()) with U<int()> & [impl.clang]) */
    for (size_t i = 0; i < operands.size(); i++)
        if (i == 0 || op != PreprocessingOpOrPunc::LeftParenthesis)
            require_complete(operands[i].type);
    /* /3.3: whether built-in candidates ([over.built]) may be viable: each
       class operand needs a conversion function to a type that is no class.
       The built-in , & and -> take no part (/9), nor, for a class left
       operand, does = (/4) */
    const bool call = op == PreprocessingOpOrPunc::LeftParenthesis;
    const bool logical = op == PreprocessingOpOrPunc::Exclamation ||
                         op == PreprocessingOpOrPunc::AmpersandAmpersand ||
                         op == PreprocessingOpOrPunc::BarBar;
    bool builtins = !call && op != PreprocessingOpOrPunc::Equal &&
                    op != PreprocessingOpOrPunc::Comma &&
                    op != PreprocessingOpOrPunc::Arrow;
    for (const ExpressionMeaning &e : operands)
        if (builtins && class_operand(e))
            builtins = converts_to_non_class(
                class_of(type_table[e.type.unqualified()].entity), logical);
    /* [over.match.oper], Table 15: a=b, a[b] and (by [over.call.object]) a(b)
       have member candidates alone: a of class type */
    bool member_only = op == PreprocessingOpOrPunc::Equal ||
                       op == PreprocessingOpOrPunc::LeftBracket ||
                       op == PreprocessingOpOrPunc::LeftParenthesis ||
                       op == PreprocessingOpOrPunc::Arrow;
    const bool subscript =
        op == PreprocessingOpOrPunc::LeftBracket && operands.size() == 2;
    const bool modifying =
        compound_assignment_operator(op) != PreprocessingOpOrPunc::Count;
    if (op == PreprocessingOpOrPunc::Equal &&
        type_table[operands[0].type.unqualified()].kind !=
            Type::Kind::ClassType)
        return AnalysisResult::WellFormed;
    if (member_only && !(subscript && builtins) && !class_operand(operands[0]))
        return AnalysisResult::WellFormed;
    if (operators_held && operator_may_be_held(op)) {
        /* (the detail names the first declaration not analysed that may
           declare an operator function: --why follows it) */
        char at2[256] = "a declaration not analysed";
        if (operators_held_at) {
            SourcePosition where = tokens.position(operators_held_at);
            snprintf(at2, sizeof at2,
                     "an operator function may be declared by the "
                     "declaration at %s:%u:%u, not analysed",
                     where.file_name, where.line, where.column);
        }
        AnalysisResult refused =
            not_supported_because(n, "over.match.oper", at2);
        unsupported[unsupported.size() - 1].holder = operators_holder;
        unsupported[unsupported.size() - 1].follows_error =
            !operators_held_unknown;
        return refused;
    }
    OwnedArray<OverloadCandidate> candidates;
    auto stripped = [&](QualifiedType t) {
        const struct Type &r = type_table[t.unqualified()];
        if (r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference)
            t = r.operand;
        return t.unqualified();
    };
    /* the candidates named name for the operands, in their order or (for a
       synthesized candidate) reversed */
    auto collect = [&](uint32_t name, bool rewritten,
                       bool reversed) -> AnalysisResult {
        size_t count = operands.size();
        auto operand = [&](size_t i) -> const ExpressionMeaning & {
            if (reversed)
                return operands[count - 1 - i];
            return operands[i];
        };
        /* /3.1: "If T1 is a complete class type or a class currently being
           defined, the set of member candidates is the result of the
           qualified lookup of T1::operator@ ([over.call.func]); otherwise,
           the set of member candidates is empty." */
        OwnedArray<EntityIndex> members, others;
        bool explicit_object_members = false;
        const struct Type &t1 = type_table[operand(0).type.unqualified()];
        bool members_looked_up = t1.kind == Type::Kind::ClassType;
        if (members_looked_up) {
            EntityIndex c = t1.entity;
            with_value(querying, querying + 1,
                       [&] { return require_complete(declared_or_none(c)); });
            /* (incomplete and not being defined: no member candidates) */
            if (entity_table[c].kind == Entity::Kind::ClassType &&
                !entity_table[c].defined && !entity_table[c].details().size)
                members_looked_up = false;
        }
        if (members_looked_up) {
            const sema::Class c = class_of(t1.entity);
            /* ([temp.inst]/1: a specialization whose implicit
               instantiation this declaration found ill-formed) */
            InstantiationRef made = entity_table[c].instantiation;
            if (entity_table[c].kind != Entity::Kind::ClassType && made &&
                instantiations[made].class_ill_formed &&
                instantiations[made].failed_in == current_declaration)
                return ill_formed(n,
                                  "the class specialization of the operand is "
                                  "ill-formed",
                                  "temp.inst");
            if (entity_table[c].kind != Entity::Kind::ClassType ||
                !entity_table[c].details().size)
                return not_supported_because(
                    n, "over.match.oper",
                    "an operator on a left operand class that is incomplete or "
                    "not a plain class");
            LookupResult found = lookup_qualified(c, name, LookupFilter::Any);
            /* [class.copy.assign]/2, [class.member.lookup]: a class's copy
               assignment operator, declared or implicit, hides its bases'
               operator=; one that assigns the bytes is no entity */
            if (op == PreprocessingOpOrPunc::Equal &&
                entity_table[c].bytewise_assignment)
                found = LookupResult{};
            EntityIndex templates = {};
            if (found.unknown && !found.ambiguous && !found.entity &&
                member_function_template_of(index_of(found.unknown_entity)))
                templates = index_of(found.unknown_entity);
            else if (found.entity && !found.ambiguous)
                templates = member_templates_of(
                    declared_or_none(index_of(found.entity)));
            /* [over.match.funcs]/4 (C++23): the member functions with an
               explicit object parameter take every operand as an
               argument, as non-member candidates do */
            bool explicit_members = false, implicit_members = false;
            if (templates) {
                OwnedArray<TemplateRef> group;
                function_template_overloads(declared_or_none(templates), group);
                for (TemplateRef g : group) {
                    if (entity_table[function_templates[g].entity]
                            .explicit_object)
                        explicit_members = true;
                    else
                        implicit_members = true;
                }
            }
            for (EntityIndex overload : overloads_of(index_of(found.entity))) {
                if (entity_table[overload].explicit_object)
                    explicit_members = true;
                else
                    implicit_members = true;
            }
            if (explicit_members && implicit_members)
                return not_supported_because(
                    n, "over.match.funcs",
                    "member operators with and without an explicit object "
                    "parameter in one set");
            explicit_object_members = explicit_members;
            if (templates) {
                /* [temp.mem]/1: member operator function templates, their
                   specializations deduced from the other operands
                   ([temp.over]/1) member candidates */
                OwnedArray<ExpressionMeaning> rest;
                size_t first_operand = 1;
                if (explicit_members)
                    first_operand = 0;
                for (size_t i = first_operand; i < count; i++)
                    rest.append(operand(i));
                if (postfix)
                    rest.append(integer_constant(FundamentalType::Int, 0, at));
                size_t first = candidates.size();
                VTRY(r, member_template_candidates(
                            n, declared_of(templates), !explicit_members,
                            {rest.data(), rest.size()}, candidates));
                for (size_t i = first; i < candidates.size(); i++) {
                    candidates[i].rewritten = rewritten;
                    candidates[i].reversed = reversed;
                }
            } else if (found.unknown || found.ambiguous) {
                return not_supported_because(
                    n, "over.match.oper",
                    "an operator whose member lookup is unknown or ambiguous");
            }
            if (!found.entity && templates) {
                /* the functions a held name of member templates also has
                   (a base's a using-declaration introduced beside the
                   templates of another base) are on its record of them */
                EntityIndex own = entity_table.find(c, name);
                for (const TemplateNameFunction &x : template_name_functions)
                    if (x.name == own && own)
                        members.append(x.function);
            }
            if (found.entity) {
                if (entity_table[index_of(found.entity)].kind !=
                        Entity::Kind::Function ||
                    (!entity_table[index_of(found.entity)].nonstatic_member &&
                     !entity_table[index_of(found.entity)].explicit_object &&
                     op != PreprocessingOpOrPunc::LeftParenthesis &&
                     op != PreprocessingOpOrPunc::LeftBracket))
                    return not_supported_because(
                        n, "over.match.oper",
                        "a member operator name that is not a usable member "
                        "function");
                overload_set(function_or_none(index_of(found.entity)), members);
                if (op == PreprocessingOpOrPunc::Equal)
                    remove_hidden_assignments(c, members);
            }
        }
        /* /3.2: "The set of non-member candidates is the result of the
           unqualified lookup of operator@ in the context of the expression
           according to the usual rules for name lookup in unqualified
           function calls ([basic.lookup.argdep]) except that all member
           functions are ignored." */
        if (member_only) {
            function_candidates(members, !explicit_object_members, candidates);
            return AnalysisResult::WellFormed;
        }
        /* /3.2's condition on a non-member candidate's type when no operand
           has a class type (quoted below) */
        auto takes_enumeration = [&](QualifiedType function) {
            const struct Type &f = type_table[function.unqualified()];
            CheckedSpan<const QualifiedType> parameters =
                type_table.parameters(function.unqualified());
            for (size_t i = 0; i < count && i < f.parameter_count; i++)
                if (type_table[operand(i).type.unqualified()].kind ==
                        Type::Kind::Enumeration &&
                    stripped(parameters[i]) == operand(i).type.unqualified())
                    return true;
            return false;
        };
        OwnedArray<EntityIndex> declared;
        collected_names = declared;
        LookupResult found = lookup_unqualified(name, LookupFilter::NonMembers);
        collected_names = none_value;
        /* [namespace.udir]/6: functions of several namespaces are one
           overload set */
        bool several = functions_of_several_namespaces(found, declared);
        /* [temp.over]/1: operator function templates by that name, whose
           specializations deduced from the operands are candidates too */
        OwnedArray<EntityIndex> held_names;
        if (found.unknown && !found.ambiguous &&
            function_template_of(
                declared_or_none(index_of(found.unknown_entity))))
            held_names.append(index_of(found.unknown_entity));
        else if ((found.unknown && !several) || found.ambiguous) {
            AnalysisResult refused = not_supported_because(
                n, "over.match.oper",
                "an operator whose non-member lookup is unknown or ambiguous");
            if (found.unknown_entity)
                last_unsupported_held_by(
                    declared_or_none(index_of(found.unknown_entity)));
            return refused;
        }
        OwnedArray<EntityIndex> set;
        if (several) {
            for (EntityIndex d : declared) {
                bool present = false;
                for (EntityIndex have : set)
                    present = present || have == d;
                if (!present)
                    set.append(d);
            }
        } else if (found.entity) {
            const Entity &x = entity_table[index_of(found.entity)];
            /* (a block-scope using-declaration of the namespace's
               operator, which keeps argument-dependent lookup
               ([basic.lookup.argdep]/3: only a block-scope function
               declaration suppresses it): gtest's Message::operator<< with
               using ::operator<<) */
            bool block_using =
                !found.found_in.namespace_scope(*this) &&
                entity_table[found.found_in].kind != Entity::Kind::ClassType &&
                entity_table.bound_by_using(found.found_in, name);
            if (x.kind != Entity::Kind::Function ||
                !is_namespace(declared_or_none(x.enclosing)) ||
                (!found.found_in.namespace_scope(*this) && !block_using))
                return not_supported_because(
                    n, "over.match.oper",
                    "a non-member operator name that is not a namespace-scope "
                    "function");
            set.append(index_of(found.entity));
        }
        /* [namespace.udir]/6: an operator function template of a nominated
           namespace and functions of the scope the directive appears in
           are one overload set: the lookup is unknown for the template, but
           the functions it collected are candidates too */
        if (!held_names.empty()) {
            for (EntityIndex d : declared) {
                if (entity_table[d].kind != Entity::Kind::Function ||
                    !is_namespace(declared_or_none(entity_table[d].enclosing)))
                    continue;
                bool present = false;
                for (EntityIndex have : set)
                    present = present || have == d;
                if (!present)
                    set.append(d);
            }
        }
        OwnedArray<QualifiedType> types;
        for (const ExpressionMeaning &e : operands) {
            /* [basic.lookup.argdep]/3: an overload set named with a
               template-id: the function templates' parameter types are
               not looked at, only the template-arguments' */
            if (e.entity &&
                entity_table[index_of(e.entity)].kind ==
                    Entity::Kind::Function &&
                entity_table[index_of(e.entity)].instantiation) {
                const InstantiationRecord &q =
                    instantiations[entity_table[index_of(e.entity)]
                                       .instantiation];
                for (const auto &argument :
                     template_arguments.run(q.first_argument, q.argument_count))
                    if (argument.kind == TemplateArgument::KindT::Type)
                        types.append(argument.type);
                continue;
            }
            types.append(e.type);
        }
        EntityIndex known = {};
        if (!held_names.empty())
            known = held_names[0];
        EntityIndex incomplete_by = {};
        if (!argument_dependent_lookup(name, types, set,
                                       declared_or_none(known), held_names,
                                       incomplete_by)) {
            AnalysisResult refused =
                not_supported_because(n, "basic.lookup.argdep",
                                      "an operator whose argument-dependent "
                                      "lookup could not be completed");
            last_unsupported_held_by(declared_or_none(incomplete_by));
            return refused;
        }
        if (!held_names.empty()) {
            OwnedArray<TemplateRef> group;
            OwnedArray<EntityIndex> associated_classes, associated_spaces;
            if (!associated_namespaces(types, associated_classes,
                                       associated_spaces))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "an operator whose associated namespaces could not be "
                    "determined");
            for (EntityIndex held : held_names) {
                OwnedArray<TemplateRef> one;
                function_template_overloads(declared_or_none(held), one);
                for (TemplateRef t : one) {
                    const FunctionTemplate &entry = function_templates[t];
                    bool visible = !entry.hidden_friend;
                    if (entry.hidden_friend)
                        for (EntityIndex cls : associated_classes)
                            if (cls == entry.friend_class)
                                visible = true;
                    if (visible)
                        group.append(t);
                }
                inline_set_functions(declared_of(held), set);
            }
            OwnedArray<ExpressionMeaning> in_order;
            for (size_t i = 0; i < count; i++)
                in_order.append(operand(i));
            if (postfix)
                in_order.append(integer_constant(FundamentalType::Int, 0, at));
            size_t first = candidates.size();
            VTRY(r, template_candidates(n, group,
                                        {in_order.data(), in_order.size()},
                                        candidates));
            size_t kept = first;
            for (size_t i = first; i < candidates.size(); i++) {
                /* /3.2 for a specialization too (as below): libc++'s
                   iterator operator+(difference_type, ...) is no candidate
                   of an enumeration's */
                if (!any_class && candidates[i].type.unqualified() &&
                    !takes_enumeration(candidates[i].type))
                    continue;
                candidates[kept] = candidates[i];
                candidates[kept].rewritten = rewritten;
                candidates[kept].reversed = reversed;
                kept++;
            }
            candidates.resize(kept);
        }
        for (EntityIndex e : set)
            overload_set(function_or_none(e), others);
        /* [temp.dep.candidate]/1: of the functions declared after the
           template, only argument-dependent lookup's are candidates, and
           only for a dependent expression.  Whether this one was is not
           known here: one of an associated namespace is a candidate marked
           late, which overload resolution takes only where no other
           function is viable */
        OwnedArray<EntityIndex> late;
        if (lookup_horizon && source_order.horizon == lookup_horizon) {
            /* [basic.lookup.argdep]/4: not templated, so nothing declared
               after the function is found, by either lookup */
            size_t kept = 0;
            for (EntityIndex e : others)
                if (!declared_after_source_order(function_of(e)))
                    others[kept++] = e;
            others.resize(kept);
        } else if (found.past_horizon) {
            OwnedArray<EntityIndex> associated_classes, associated_spaces;
            if (!associated_namespaces(types, associated_classes,
                                       associated_spaces))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "an operator whose associated namespaces could not be "
                    "determined");
            size_t kept = 0;
            size_t extra = 0;
            if (postfix)
                extra = 1;
            for (EntityIndex e : others) {
                /* [over.match.oper]/3.2 (below): without a class operand
                   it is no candidate, declared early or late */
                if (!any_class && !takes_enumeration(entity_table[e].type))
                    continue;
                /* [over.oper]: nor is one of another arity (the binary
                   operator& of a flag enumeration for a unary &) viable */
                if (signature(e).parameter_count() != count + extra)
                    continue;
                uint32_t d = entity_table[e].first_declaration;
                if (entity_table[e].enclosing != found.found_in || !d ||
                    entity_table.declaration(d).node.first_token() <=
                        lookup_horizon) {
                    others[kept++] = e;
                    continue;
                }
                for (EntityIndex space : associated_spaces) {
                    if (space != found.found_in)
                        continue;
                    /* [over.ics.rank]/3.2: where the operator takes each
                       operand's own enumeration type by value, its exact
                       match beats the built-in candidate's promotion
                       (libstdc++'s operator& of _Ios_Fmtflags, declared
                       after __ostream_insert) */
                    bool exact = !any_class;
                    {
                        CheckedSpan<const QualifiedType> params =
                            signature(e).parameters();
                        for (size_t k = 0; k < count && exact; k++)
                            if (k >= params.size() ||
                                params[k].unqualified() !=
                                    operand(k).type.unqualified())
                                exact = false;
                    }
                    if (exact) {
                        others[kept++] = e;
                        continue;
                    }
                    /* a built-in candidate of an unscoped enumeration
                       would be the other viable one: not told apart */
                    for (size_t k = 0; k < count && !any_class; k++) {
                        if (unscoped_enumeration(operand(k).type))
                            return not_supported_because(
                                n, "temp.dep.candidate",
                                "an operator declared after the template in "
                                "an associated namespace");
                    }
                    /* an operand's class declared after the template can
                       only be a dependent expression's: the declaration
                       is argument-dependent lookup's, a candidate as any
                       other ([temp.dep.candidate]/1) */
                    bool dependent = false;
                    for (size_t k = 0; k < count; k++) {
                        const Type &t =
                            type_table[operand(k).type.unqualified()];
                        if (t.kind != Type::Kind::ClassType)
                            continue;
                        uint32_t first =
                            entity_table[t.entity].first_declaration;
                        if (first &&
                            entity_table.declaration(first).node.first_token() >
                                lookup_horizon)
                            dependent = true;
                    }
                    if (dependent)
                        others[kept++] = e;
                    else
                        late.append(e);
                }
            }
            others.resize(kept);
        }
        size_t first_member = candidates.size();
        function_candidates(members, !explicit_object_members, candidates);
        for (size_t i = first_member; i < candidates.size(); i++) {
            candidates[i].rewritten = rewritten;
            candidates[i].reversed = reversed;
        }
        /* "However, if no operand has a class type, only those non-member
           functions in the lookup set that have a first parameter of type T1
           or "reference to cv T1", when T1 is an enumeration type, or (if
           there is a right operand) a second parameter of type T2 or
           "reference to cv T2", when T2 is an enumeration type, are
           candidate functions." */
        for (EntityIndex e : others) {
            const Entity &x = entity_table[e];
            if (!any_class && !takes_enumeration(x.type))
                continue;
            OverloadCandidate c;
            c.function = e;
            c.type = x.type;
            c.rewritten = rewritten;
            c.reversed = reversed;
            candidates.append(c);
        }
        for (EntityIndex e : late) {
            OverloadCandidate c;
            c.function = e;
            c.type = entity_table[e].type;
            c.rewritten = rewritten;
            c.reversed = reversed;
            c.late = true;
            candidates.append(c);
        }
        return AnalysisResult::WellFormed;
    };
    AnalysisResult r = collect(operator_name(op), false, false);
    /* /3.4: "For the != operator ([expr.eq]), the rewritten candidates
       include all non-rewritten candidates for the expression x == y.  For
       the equality operators, the rewritten candidates also include a
       synthesized candidate, with the order of the two parameters reversed,
       for each non-rewritten candidate for the expression y == x." */
    bool rewrites = tokens.files.behavior.has(
                        LanguageFeature::ThreeWayComparisonOperator) &&
                    (op == PreprocessingOpOrPunc::EqualEqual ||
                     op == PreprocessingOpOrPunc::ExclamationEqual);
    uint32_t equality = operator_name(PreprocessingOpOrPunc::EqualEqual);
    if (r == AnalysisResult::WellFormed && rewrites &&
        op == PreprocessingOpOrPunc::ExclamationEqual)
        r = collect(equality, true, false);
    if (r == AnalysisResult::WellFormed && rewrites)
        r = collect(equality, true, true);
    /* "For the relational ([expr.rel]) operators, the rewritten candidates
       include all non-rewritten candidates for the expression x <=> y.  For
       the relational ([expr.rel]) and three-way comparison ([expr.spaceship])
       operators, the rewritten candidates also include a synthesized
       candidate, with the order of the two parameters reversed, for each
       non-rewritten candidate for the expression y <=> x." */
    bool three_way =
        tokens.files.behavior.has(
            LanguageFeature::ThreeWayComparisonOperator) &&
        (op == PreprocessingOpOrPunc::Spaceship ||
         (is_comparison(op) && op != PreprocessingOpOrPunc::EqualEqual &&
          op != PreprocessingOpOrPunc::ExclamationEqual));
    uint32_t spaceship = operator_name(PreprocessingOpOrPunc::Spaceship);
    if (r == AnalysisResult::WellFormed && three_way &&
        op != PreprocessingOpOrPunc::Spaceship)
        r = collect(spaceship, true, false);
    if (r != AnalysisResult::WellFormed)
        return r;
    if (three_way)
        VTRY_SET(r, collect(spaceship, true, true));
    /* [over.match.oper] (P2468R2, C++23's /4; clang applies it to C++20):
       a rewritten operator== candidate is one only where it is a rewrite
       target with its first operand */
    if (r == AnalysisResult::WellFormed && rewrites) {
        size_t kept = 0;
        for (size_t i = 0; i < candidates.size(); i++) {
            const OverloadCandidate &c = candidates[i];
            size_t first = 0;
            if (c.reversed)
                first = operands.size() - 1;
            if (c.rewritten && entity_table[c.function].name == equality &&
                !rewrite_target(c, operands[first].type))
                continue;
            candidates[kept++] = candidates[i];
        }
        candidates.resize(kept);
    }
    if (op == PreprocessingOpOrPunc::Equal) {
        /* [over.match.viable]/3: a function whose constraints are not
           satisfied is none; [over.match.funcs]/8: nor is a defaulted move
           assignment operator that is deleted */
        size_t kept = 0;
        for (size_t i = 0; i < candidates.size(); i++)
            if (!candidates[i].function ||
                (!entity_table[candidates[i].function].constraint_unsatisfied &&
                 !ignored_by_overload_resolution(
                     function_of(candidates[i].function))))
                candidates[kept++] = candidates[i];
        candidates.resize(kept);
    }
    /* (/1: with no operator function a candidate, an enumeration's operator
       is the built-in one) */
    if (builtins && (any_class || !candidates.empty()))
        VTRY_SET(r, builtin_candidates(n, op, postfix, operands, candidates));
    if (call && class_operand(operands[0]))
        VTRY_SET(
            r,
            surrogate_candidates(
                n, class_of(type_table[operands[0].type.unqualified()].entity),
                candidates));
    if (candidates.empty())
        return AnalysisResult::WellFormed;
    /* [over.match.oper]/2, Table 15: a@ is "(a).operator@ (0)" or
       "operator@(a, 0)" */
    OwnedArray<ExpressionMeaning> arguments;
    OwnedArray<SyntaxElement> argument_syntax;
    for (size_t i = 0; i < operands.size(); i++) {
        arguments.append(operands[i]);
        argument_syntax.append(syntax[i]);
    }
    if (postfix) {
        ExpressionMeaning zero = integer_constant(FundamentalType::Int, 0, at);
        arguments.append(zero);
        argument_syntax.append(SyntaxElement{});
    }
    size_t chosen = 0;
    bool none_viable = false;
    r = best_viable_function(n, candidates, none_value, arguments, chosen,
                             none_viable, true, argument_syntax);
    if (r == AnalysisResult::WellFormed && none_viable &&
        op == PreprocessingOpOrPunc::Equal && !candidates.empty())
        /* the class's implicit and defaulted assignment operators are among
           the candidates ([class.copy.assign]/2, /4) and a built-in = has
           no class left operand ([over.match.viable]/4) */
        return ill_formed(n, "no viable overloaded operator= for the operands",
                          "over.match.oper");
    if (r != AnalysisResult::WellFormed || none_viable)
        /* /9: none viable, the built-in operator's meaning (whose rules
           reject an operand of class type) */
        return r;
    const OverloadCandidate &c = candidates[chosen];
    if (c.builtin != OverloadCandidate::Builtin::None) {
        /* /11: the operands converted for the built-in operator, which the
           caller applies; a binary one that modifies no operand here */
        VTRY_SET(r, convert_for_builtin(n, c, operands));
        if (operands.size() != 2 || !any_class || logical || modifying ||
            subscript || call)
            return AnalysisResult::WellFormed;
        VTRY_SET(r, builtin_binary(n, at, op, operands[0], operands[1], m));
        handled = true;
        return AnalysisResult::WellFormed;
    }
    Optional<sema::Declared> f = declared_or_none(c.function);
    if (c.template_index) {
        /* [temp.inst]/4: the specialization chosen is referenced: its
           definition is instantiated (a candidate's declaration only was,
           in an unevaluated context) */
        OwnedArray<TemplateArgument> deduced;
        OwnedArray<ExpressionMeaning> in_order;
        for (size_t i = 0; i < arguments.size(); i++) {
            if (c.reversed)
                in_order.append(arguments[arguments.size() - 1 - i]);
            else
                in_order.append(arguments[i]);
        }
        /* (a member's object is no argument to deduce from) */
        size_t skip = c.member;
        r = deduce_from_call(n, c.template_index,
                             {in_order.data() + skip,
                              static_cast<uint32_t>(in_order.size() - skip)},
                             deduced);
        if (r != AnalysisResult::WellFormed)
            return r;
        VTRY_SET(r,
                 instantiate(n,
                             template_name_of(
                                 function_templates[c.template_index].entity),
                             deduced.data(), deduced.size(), f));
    }
    const Entity &x = entity_table[index_of(f)];
    const struct Type &type = type_table[x.type.unqualified()];
    /* the arguments in the order of the function's parameters: y, x for a
       synthesized candidate (/9: "y == x") */
    OwnedArray<ExpressionMeaning> ordered;
    OwnedArray<SyntaxElement> ordered_syntax;
    for (size_t i = 0; i < arguments.size(); i++) {
        size_t k = i;
        if (c.reversed)
            k = arguments.size() - 1 - i;
        ordered.append(arguments[k]);
        ordered_syntax.append(argument_syntax[k]);
    }
    bool from_three_way = c.rewritten && x.details().implemented ==
                                             PreprocessingOpOrPunc::Spaceship;
    /* (the outermost operator's: the rewritten (x <=> y) @ 0 resolves an
       operator of its own) */
    if (overloaded_operator_depth == 1)
        operator_from_three_way = from_three_way;
    if (c.rewritten && !from_three_way) {
        /* /9: "If a rewritten operator== candidate is selected by overload
           resolution for an operator @, its return type shall be cv bool" */
        QualifiedType result =
            QualifiedType::make(type.operand.unqualified(), cv_none);
        auto result_enum = enumeration_of(result);
        /* [impl.clang] an integral or unscoped enumeration type is accepted
           too (V8's `int operator==`), with a warning there: != converts it
           to bool below, == keeps it.  Not in a substitution, where clang
           takes the expression as invalid ([temp.deduct]/8) */
        bool accepted_extension =
            !substituting && (is_integral(result) ||
                              (result_enum && !result_enum->scoped(*this)));
        if (fundamental_of(result) != FundamentalType::Bool &&
            !accepted_extension)
            return ill_formed(n,
                              "a rewritten operator== candidate selected by "
                              "overload resolution shall have the return type "
                              "cv bool",
                              "over.match.oper");
    }
    EntityIndex object_class = type_table[ordered[0].type.unqualified()].entity;
    if (c.member) {
        /* [class.access]/4: "access control is applied to the function
           selected by overload resolution" */
        VTRY(allowed,
             member_access_allowed(n.first_token(), declared_of(index_of(f)),
                                   class_or_none(object_class)));
    }
    /* [dcl.fct.def.delete]/2 */
    VTRY_SET(r, deleted_use(at, function_of(index_of(f))));
    if (c.member && x.trivial && op == PreprocessingOpOrPunc::Equal &&
        operands.size() == 2) {
        /* [class.copy.assign]/9: selected and accessible, a trivial one
           copies the bytes: the built-in assignment's meaning, as for a
           class that assigns its bytes (class_assignment), of the base
           class subobject where a using-declaration named a base's */
        if (x.enclosing != object_class)
            VTRY_SET(r, to_base(at, class_of(x.enclosing), operands[0], false,
                                true));
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning callee;
    callee.type = x.type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = declared_or_none(index_of(f));
    SemanticIndex object = {};
    EntityIndex member = {};
    if (c.member) {
        /* [over.binary]/1: "If a member function is selected, the expression
           is interpreted as x . operator @ ( y )" */
        ExpressionMeaning e = ordered[0];
        /* [class.access.base]/6: a member a using-declaration of the
           object's class names: the object converts to the naming class,
           and from it to the member's class regardless of the bases'
           access (the using-declaration's own was checked) */
        bool by_using = x.nonstatic_member && x.enclosing != object_class &&
                        entity_table.bound_by_using(object_class, x.name);
        if (by_using)
            VTRY_SET(r, to_base(at, class_of(x.enclosing), e, false, true));
        ExpressionMeaning address;
        address.type =
            QualifiedType::make(type_table.pointer_to(e.type), cv_none);
        address.category = ValueCategory::Prvalue;
        address.evaluation = Constness::NotConstant;
        address.node =
            expression_node(SemanticNode::Kind::Address, address, at, e.node);
        if (x.nonstatic_member && x.enclosing != object_class && !by_using) {
            /* [over.match.funcs]/4: the implicit object argument
               designates the selected function's base class subobject. */
            QualifiedType base = QualifiedType::make(
                entity_table[x.enclosing].type.unqualified(), e.type.cv());
            QualifiedType pointer =
                QualifiedType::make(type_table.pointer_to(base), cv_none);
            VTRY_SET(r,
                     pointer_to_base(at, class_of(object_class),
                                     class_of(x.enclosing), pointer, address));
        }
        object = address.node;
        member = index_of(f);
        note_chosen(declared_or_none(index_of(f)));
        if (!x.nonstatic_member) {
            /* [over.match.funcs]/4: a static member function: the object
               expression is evaluated and discarded */
            callee.node = expression_node(SemanticNode::Kind::Entity, callee,
                                          at, index_of(f).index());
            callee.node = expression_node(SemanticNode::Kind::Comma, callee, at,
                                          e.node, callee.node);
            object = {};
            member = {};
        }
    } else {
        /* "Otherwise, if a non-member function is selected, the expression
           is interpreted as operator @ ( x , y )" */
        note_chosen(declared_or_none(index_of(f)));
        callee.node = expression_node(SemanticNode::Kind::Entity, callee, at,
                                      index_of(f).index());
    }
    /* the arguments for the parameters: a member's object is not one */
    OwnedArray<ExpressionMeaning> call_arguments;
    OwnedArray<SyntaxElement> call_syntax;
    for (size_t i = 0; i < ordered.size(); i++) {
        if (c.member && i == 0)
            continue;
        call_arguments.append(ordered[i]);
        call_syntax.append(ordered_syntax[i]);
    }
    if (contains_placeholder(entity_table[index_of(f)].type)) {
        VTRY(ur, undeduced_use(at, function_or_variable_of(index_of(f))));
        callee.type = entity_table[index_of(f)].type;
        if (callee.node)
            callee.node =
                semantics.with(callee.node, [&](SemanticNode &changed) {
                    changed.type = callee.type;
                });
    }
    ScopedValue<EntityIndex> callee_scope(explicit_object_callee, index_of(f));
    VTRY_SET(r, call_with(n, callee, entity_table[index_of(f)].type, object,
                          function_or_none(member), call_syntax, call_arguments,
                          m, true));
    if (from_three_way) {
        /* /8: "If a rewritten operator<=> candidate is selected by overload
           resolution for an operator @, x @ y is interpreted as 0 @ (y <=>
           x) if the selected candidate is a synthesized candidate with
           reversed order of parameters, or (x <=> y) @ 0 otherwise, using
           the selected rewritten operator<=> candidate." */
        ExpressionMeaning zero = integer_constant(FundamentalType::Int, 0, at);
        zero.zero_literal = true;
        ExpressionMeaning three = m;
        ExpressionMeaning *left = &three, *right = &zero;
        if (c.reversed) {
            left = &zero;
            right = &three;
        }
        if (fundamental_of(three.type) == FundamentalType::None) {
            OwnedArray<ExpressionMeaning> cmp_ops;
            OwnedArray<SyntaxElement> cmp_syn;
            cmp_ops.append(*left);
            cmp_ops.append(*right);
            cmp_syn.append(SyntaxElement{});
            cmp_syn.append(SyntaxElement{});
            bool cmp_handled = false;
            VTRY_SET(r, overloaded_operator(n, at, op, false, cmp_syn, cmp_ops,
                                            cmp_handled, m));
            if (!cmp_handled)
                return not_supported_because(
                    n, "over.match.oper",
                    "a comparison rewritten through operator<=> with no "
                    "handled operator");
            handled = true;
            return AnalysisResult::WellFormed;
        }
        r = operand_value(n, *left);
        if (r == AnalysisResult::WellFormed)
            r = operand_value(n, *right);
        if (r == AnalysisResult::WellFormed)
            r = comparison(n, op, *left, *right, m);
        VTRY_SET(r, binary_built(r, at, op, *left, *right, m));
    }
    if (c.rewritten && op == PreprocessingOpOrPunc::ExclamationEqual) {
        /* /9: x != y is "!(x == y)", or "!(y == x)" */
        VTRY_SET(r, contextual_bool(n, m));
        ExpressionMeaning negated;
        negated.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Bool), cv_none);
        negated.category = ValueCategory::Prvalue;
        /* a constant expression where the call is one ([expr.const]) */
        negated.evaluation = m.evaluation;
        negated.node =
            expression_node(SemanticNode::Kind::Unary, negated, at, m.node, 0,
                            PreprocessingOpOrPunc::Exclamation);
        m = negated;
    }
    handled = true;
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::unary_operator_function(
    SyntaxRef n, TokenIndex at, PreprocessingOpOrPunc op, bool postfix,
    SyntaxElement s, ExpressionMeaning &operand, bool &handled)
{
    OwnedArray<SyntaxElement> syntax;
    OwnedArray<ExpressionMeaning> operands;
    syntax.append(s);
    operands.append(operand);
    ExpressionMeaning result;
    AnalysisResult r = overloaded_operator(n, at, op, postfix, syntax, operands,
                                           handled, result);
    /* not handled: converted for the built-in operator ([over.built]) */
    if (r == AnalysisResult::WellFormed) {
        operand = operands[0];
        if (handled)
            operand = result;
    }
    return r;
}

AnalysisResult SemanticAnalysis::binary_operator_function(
    SyntaxRef n, TokenIndex at, PreprocessingOpOrPunc op,
    SyntaxElement left_syntax, ExpressionMeaning &left,
    SyntaxElement right_syntax, ExpressionMeaning &right, bool &handled,
    ExpressionMeaning &m)
{
    OwnedArray<SyntaxElement> syntax;
    OwnedArray<ExpressionMeaning> operands;
    syntax.append(left_syntax);
    operands.append(left);
    syntax.append(right_syntax);
    operands.append(right);
    AnalysisResult r =
        overloaded_operator(n, at, op, false, syntax, operands, handled, m);
    if (r == AnalysisResult::WellFormed && !handled &&
        (op == PreprocessingOpOrPunc::LeftBracket ||
         op == PreprocessingOpOrPunc::Equal ||
         compound_assignment_operator(op) != PreprocessingOpOrPunc::Count)) {
        /* a subscript's or assignment's operands converted for the built-in
           operator */
        left = operands[0];
        right = operands[1];
    }
    return r;
}

/* [namespace.udecl]/4, /15: a base's operator= a using-declaration of class c
   names is hidden by c's own, implicit or not, of the same parameter (a
   CRTP base's operator=(const Derived &)) */
void SemanticAnalysis::remove_hidden_assignments(
    sema::Class c, OwnedArray<EntityIndex> &members) const
{
    size_t kept = 0;
    for (EntityIndex f : members) {
        bool hidden = false;
        for (EntityIndex own : members)
            if (entity_table[f].enclosing != c &&
                entity_table[own].enclosing == c &&
                same_parameters(type_table, entity_table[f].type.unqualified(),
                                entity_table[own].type.unqualified()))
                hidden = true;
        if (!hidden)
            members[kept++] = f;
    }
    members.resize(kept);
}

/*
 * [over.match.oper] (P2468R2, C++23's /4, which clang applies to C++20): a
 * function or function template F named operator== is a rewrite target
 * with first operand o unless a search for operator!= in a scope S finds
 * one that would correspond to F if its name were operator== (the same
 * parameter-type-list and qualifiers; for templates equivalent ones,
 * [temp.over.link]/7).  S is the class of o when F is a member, else the
 * namespace F is a member of (not one a using-declaration named it in).
 * A search is of S alone: no inline namespace, no base.
 */
bool SemanticAnalysis::rewrite_target(const OverloadCandidate &c,
                                      QualifiedType first_operand)
{
    EntityIndex f = c.function;
    if (c.template_index)
        f = function_templates[c.template_index].entity;
    sema::Scope scope = declaring_scope(f);
    if (c.member) {
        const struct Type *o = &type_table[first_operand.unqualified()];
        if (o->kind == Type::Kind::LvalueReference ||
            o->kind == Type::Kind::RvalueReference)
            o = &type_table[o->operand.unqualified()];
        if (o->kind != Type::Kind::ClassType)
            return true;
        scope = scope_at(o->entity);
    } else {
        while (!scope.global() && !scope.namespace_scope(*this))
            scope = scope.parent(*this);
    }
    EntityIndex g = entity_table.find(
        scope, operator_name(PreprocessingOpOrPunc::ExclamationEqual));
    if (!g)
        return true;
    const sema::FunctionType fp = signature(f);
    if (c.template_index) {
        const FunctionTemplate &own = function_templates[c.template_index];
        /* (the templates g, or one it shadows, holds: not
           function_template_overloads', which adds the inline
           namespaces') */
        const RecordChains &chains = held_templates();
        for (EntityIndex h = g; h;
             h = entity_table[h].details().using_shadow_of)
            for (uint32_t i = chains.first(h); i; i = chains.after(i)) {
                const FunctionTemplate &other =
                    function_templates[TemplateRef::from_number(i)];
                if (other.unusable || other.is_class || other.is_alias ||
                    other.is_variable)
                    continue;
                if (equivalent_template(
                        own, other.declaration, other.first_parameter,
                        other.parameter_count, entity_table[other.entity].type))
                    return false;
            }
        return true;
    }
    OwnedArray<EntityIndex> functions;
    if (entity_table[g].kind == Entity::Kind::Function)
        overload_set(function_or_none(g), functions);
    for (const TemplateNameFunction &named : template_name_functions)
        if (named.name == g)
            functions.append(named.function);
    for (EntityIndex other : functions) {
        const sema::FunctionType gp = signature(other);
        if (entity_table[other].kind == Entity::Kind::Function &&
            same_parameters(type_table, entity_table[f].type.unqualified(),
                            entity_table[other].type.unqualified()) &&
            fp.cv() == gp.cv() && fp.ref() == gp.ref())
            return false;
    }
    return true;
}

} // namespace cplusplus
