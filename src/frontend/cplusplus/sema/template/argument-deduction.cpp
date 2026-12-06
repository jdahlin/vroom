/*
 * argument-deduction.cpp: template argument deduction ([temp.deduct]): from a
 * type ([temp.deduct.type]) and from a function call
 * ([temp.deduct.call]), with the explicitly specified arguments and the
 * defaults.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* a pointer to a noexcept function as the pointer to the same function
   type without it ([conv.fctptr]/1); none (bits 0) for any other type */
qualified_type semantic_analysis::throwing_function_pointer(qualified_type a)
{
    const struct type pointer = type_table[a.unqualified()];
    if (pointer.kind != type::Kind::pointer)
        return {};
    const struct type f = type_table[pointer.operand.unqualified()];
    if (f.kind != type::Kind::function || !f.non_throwing)
        return {};
    checked_span<const qualified_type> parameters =
        type_table.parameters(pointer.operand.unqualified());
    owned_array<qualified_type> copied;
    for (qualified_type t : parameters)
        copied.append(t);
    type_index plain =
        type_table.function(f.operand, {copied.data(), copied.size()},
                            f.variadic, false, f.function_cv, f.function_ref);
    return qualified_type::make(type_table.pointer_to(qualified_type::make(
                                    plain, pointer.operand.cv())),
                                a.cv());
}

qualified_type semantic_analysis::remove_cv(qualified_type t, Qualifiers cv)
{
    const struct type record = type_table[t.unqualified()];
    if (record.kind != type::Kind::array)
        return qualified_type::make(t.unqualified(), t.cv().without(cv));
    qualified_type element = remove_cv(record.operand, cv);
    /* (a variable bound, GNU's VLA, keeps the expression it is) */
    if (record.variable_bound)
        return qualified_type::make(
            type_table.array_of_variable_bound(element, record.variable_bound),
            t.cv().without(cv));
    if (record.entity)
        return qualified_type::make(
            type_table.array_of_parameter_bound(element, record.entity.index(),
                                                record.bound),
            t.cv().without(cv));
    if (record.bound_known)
        return qualified_type::make(type_table.array_of(element, record.bound),
                                    t.cv().without(cv));
    return qualified_type::make(type_table.array_of_unknown_bound_of(element),
                                t.cv().without(cv));
}

/*
 * [temp.deduct.type]/1: "Template arguments can be deduced in several
 * different contexts, but in each case a type that is specified in terms
 * of template parameters (call it P) is compared with an actual type (call
 * it A), and an attempt is made to find template argument values ... that
 * will make P, after substitution of the deduced values (call it the
 * deduced A), compatible with A."  /8's forms T, cv T, T*, T&, T&&, T[N]
 * and function types.  False when P and A do not match or deductions
 * conflict.
 */
bool semantic_analysis::deduce_type(qualified_type p, qualified_type a,
                                    owned_array<template_argument> &deduced,
                                    owned_array<bool> &set, bool exact)
{
    /* [ext:clang_vla] a variable length array type is deduced from no
       template argument (clang: "no matching function"); a placeholder's
       type is (auto p = (int (*)[n])q) */
    if (has_variable_bound(a) && !placeholder_deduction)
        return false;
    const struct type &pr = type_table[p.unqualified()];
    if (pr.kind == type::Kind::template_parameter) {
        /* (P's cv-qualifiers beyond A's: [temp.deduct.call]/4.1's "more
           cv-qualified" deduced A, or 4.2's qualification conversion; the
           call's conversions check the rest.  An array's cv-qualifiers are
           its elements', [basic.type.qualifier]/3) */
        Qualifiers acv = cv_of(type_table, a);
        if (exact && p.cv().without(acv))
            return false;
        auto i = static_cast<uint32_t>(entity_table[pr.entity].value);
        qualified_type value = remove_cv(a, p.cv());
        if (entity_table[pr.entity].value >= deduced.size())
            return false;
        if (set[i] && !(deduced[i].type == value))
            return false;
        deduced[i].type = value;
        set[i] = true;
        return true;
    }
    if (!depends_on_template_parameter(p))
        return p == a;
    if (pr.kind == type::Kind::dependent &&
        entity_table[pr.entity].kind == entity::Kind::dependent_member) {
        /* [temp.deduct.type]/5.1: "The nested-name-specifier of a type that
           was specified using a qualified-id" is a non-deduced context;
           the argument's conversion is checked on the specialization.
           Comparing two declarations ([temp.over.link]/7), the same name
           of an equivalent qualifier; matching a declaration to a function
           template ([temp.deduct.decl]: a friend's, once the class is
           instantiated) a type with no template parameter in it is checked
           against the specialization's by the caller.  Matching a partial
           specialization the argument typename enable_if<C(T)>::type is
           substituted once T is deduced (substitute_specialization,
           [temp.class.spec.match]/2) */
        if (!exact || matching_substituted ||
            (matching_declaration && !depends_on_template_parameter(a)))
            return true;
        const struct type &ar = type_table[a.unqualified()];
        if (ar.kind != type::Kind::dependent || p.cv() != a.cv() ||
            entity_table[ar.entity].kind != entity::Kind::dependent_member ||
            entity_table[ar.entity].name != entity_table[pr.entity].name)
            return false;
        return deduce_type(
            qualified_type::make(type_index_in(entity_table[pr.entity].value),
                                 cv_none),
            qualified_type::make(type_index_in(entity_table[ar.entity].value),
                                 cv_none),
            deduced, set, exact);
    }
    if (pr.kind == type::Kind::dependent && exact &&
        entity_table[pr.entity].kind == entity::Kind::type_transformation) {
        /* [temp.over.link]/6: two declarations' __add_pointer(T) are
           equivalent when their operands are, the template parameters
           renamed: the operands compared as the dependent member's
           qualifiers are */
        const struct type &ar = type_table[a.unqualified()];
        if (ar.kind == type::Kind::dependent &&
            entity_table[ar.entity].kind == entity::Kind::type_transformation &&
            entity_table[ar.entity].name == entity_table[pr.entity].name &&
            p.cv() == a.cv() &&
            (entity_table[ar.entity].value >> 32) ==
                (entity_table[pr.entity].value >> 32))
            return deduce_type(
                qualified_type::make(type_index_in(static_cast<uint32_t>(
                                         entity_table[pr.entity].value)),
                                     cv_none),
                qualified_type::make(type_index_in(static_cast<uint32_t>(
                                         entity_table[ar.entity].value)),
                                     cv_none),
                deduced, set, exact);
    }
    if (pr.kind == type::Kind::dependent && !exact) {
        /* [temp.alias]/2: an alias template-id is equivalent to the
           associated type: one whose type names no template parameter
           (template<class K> using key_arg = key_type) deduces nothing
           and leaves the argument to the conversions; its template
           arguments are substituted with the parameter's type
           ([temp.alias]/4) */
        qualified_type expansion =
            entity_table[pr.entity].details().alias_expansion;
        if (expansion.unqualified() &&
            !depends_on_template_parameter(expansion))
            return true;
    }
    if (pr.kind == type::Kind::dependent &&
        !entity_table[pr.entity].instantiation) {
        /* a dependent type known by how it is written (__remove_cv(T),
           decltype(e)): [temp.deduct.type]/5.3 a non-deduced context;
           comparing two declarations, the same entity for the same
           tokens ([temp.over.link]/5).  Matching a partial
           specialization, the deduced arguments substituted into it are
           compared with the use's ([temp.class.spec.match]/2); matching a
           declaration to a function template ([temp.deduct.decl]), a type
           with no template parameter in it is checked against the
           specialization's by the caller, as for a dependent member */
        return !exact || matching_partial ||
               (matching_declaration && !depends_on_template_parameter(a)) ||
               p == a;
    }
    if (pr.kind == type::Kind::dependent) {
        /* [temp.alias]/2: an alias template-id not formed yet (a pack
           expansion among its arguments) is the associated type; one
           written as a typename-specifier names a member by a
           qualified-id, a non-deduced context
           ([temp.deduct.type]/5.1) */
        if (template_ref alias =
                template_record(specialized_template(pr.entity))) {
            const function_template &f = function_templates[alias];
            if (f.is_alias && f.definition) {
                for (token_index t = f.definition.first_token();
                     t < f.definition.end_token(); t++)
                    if (SyntaxElement::from_token(t).is(
                            standard_keyword::typename_))
                        return true;
            }
        }
        /* [temp.deduct.type]/8's TT<T>: a class template's specialization,
           whose arguments are deduced from those of A's, a
           specialization of the same template */
        const struct type &ar = type_table[a.unqualified()];
        /* comparing two declarations ([temp.over.link]/7), A a
           specialization in the other's template parameters */
        bool dependent = exact && ar.kind == type::Kind::dependent &&
                         entity_table[ar.entity].instantiation;
        /* ([temp.deduct.call]/4.1: P may be more cv-qualified) */
        if ((ar.kind != type::Kind::class_type && !dependent) ||
            (a.cv().without(p.cv())) || (exact && p.cv() != a.cv()) ||
            (!dependent && !entity_table[ar.entity].instantiation))
            return false;
        entity_index pt = specialized_template(pr.entity);
        entity_index at = specialized_template(ar.entity);
        bool ttp_trailing_pack = false;
        uint32_t ttp_fixed = 0;
        uint32_t ttp_defaulted = 0;
        if (template_template_parameter(pt)) {
            /* /8's TT<T> or TT<T, Rest...>: TT a template template-parameter,
               deduced as A's template when their parameters match
               ([temp.arg.template]/3) */
            const function_template x =
                function_templates[entity_table[pt].template_record];
            const function_template y =
                function_templates[entity_table[at].template_record];
            uint64_t k = entity_table[pt].value;
            bool x_has_pack = x.parameter_count > 0 &&
                              template_parameter_is_pack(x.first_parameter +
                                                         x.parameter_count - 1);
            /* ([temp.over.link]/7: comparing two declarations, A's
               template is the other's template template-parameter) */
            if ((y.is_parameter && !dependent) || y.primary ||
                k >= deduced.size())
                return false;
            if (x_has_pack) {
                uint32_t fixed = x.parameter_count - 1;
                if (y.parameter_count < fixed ||
                    !same_template_parameters(x.first_parameter,
                                              y.first_parameter, fixed))
                    return false;
                for (uint32_t j = fixed; j < y.parameter_count; j++) {
                    entity_index pe =
                        template_parameter_entities[y.first_parameter + j];
                    if (entity_table[pe].kind != entity::Kind::typedef_name)
                        return false;
                }
                ttp_trailing_pack = true;
                ttp_fixed = fixed;
            } else {
                for (uint32_t i = 0;
                     i < specialization_argument_count(pr.entity); i++)
                    if (specialization_template_argument(pr.entity, i).kind ==
                        template_argument::kind_t::pack) {
                        deduction_unknowns++;
                        return false;
                    }
                /* [temp.arg.template]/4 (P0522): A's template with more
                   parameters, those beyond TT's defaulted, matches when
                   A's arguments for them are the defaults, TT<T> then
                   naming the same specialization (clang) */
                if (x.parameter_count < y.parameter_count) {
                    if (!same_template_parameters(x.first_parameter,
                                                  y.first_parameter,
                                                  x.parameter_count))
                        return false;
                    /* (CWG2398, clang: in partial ordering A's other
                       arguments are not compared with the defaults) */
                    DefaultsMatch dm = DefaultsMatch::yes;
                    if (!dependent)
                        dm = trailing_arguments_are_defaults(ar.entity,
                                                             x.parameter_count);
                    switch (dm) {
                    case DefaultsMatch::yes:
                        break;
                    case DefaultsMatch::no:
                        return false;
                    case DefaultsMatch::unknown:
                        deduction_unknowns++;
                        return false;
                    }
                    ttp_defaulted = x.parameter_count;
                } else if (x.parameter_count != y.parameter_count ||
                           !same_template_parameters(x.first_parameter,
                                                     y.first_parameter,
                                                     x.parameter_count))
                    return false;
            }
            template_argument named;
            named.kind = template_argument::kind_t::template_name;
            named.value = at.index();
            if (set[k] && !(deduced[k] == named))
                return false;
            deduced[k] = named;
            set[k] = true;
        } else if (at != pt) {
            return false;
        }

        uint32_t count = specialization_argument_count(pr.entity);
        uint32_t ar_count = specialization_argument_count(ar.entity);
        if (ttp_trailing_pack && count == ttp_fixed + 1 &&
            specialization_template_argument(pr.entity, ttp_fixed).kind ==
                template_argument::kind_t::pack) {
            if (ar_count < ttp_fixed)
                return false;
            for (uint32_t i = 0; i < ttp_fixed; i++) {
                const template_argument &x =
                    specialization_template_argument(pr.entity, i);
                const template_argument &y =
                    specialization_template_argument(ar.entity, i);
                if (x.kind == template_argument::kind_t::type) {
                    if (!deduce_type(x.type, y.type, deduced, set, exact))
                        return false;
                } else if (!(x == y)) {
                    return false;
                }
            }
            owned_array<template_argument> flat;
            for (uint32_t i = ttp_fixed; i < ar_count; i++) {
                const template_argument &y =
                    specialization_template_argument(ar.entity, i);
                if (y.kind == template_argument::kind_t::pack) {
                    for (uint32_t k = 0; k < y.count; k++)
                        flat.append(pack_arguments[y.value + k]);
                } else {
                    flat.append(y);
                }
            }
            template_argument y_pack = make_pack({flat.data(), flat.size()});
            const template_argument x_pack =
                specialization_template_argument(pr.entity, ttp_fixed);
            return deduce_pack_argument(x_pack, y_pack, deduced, set);
        }
        /* [temp.deduct.type]/9: a trailing pack expansion in the pattern
           covering non-pack parameters (and possibly a trailing pack) of the
           template, e.g. Typedef<TBase, TProps...> against
           Typedef<int, Tag, Prop1, Prop2> */
        if (!dependent && count > 0 && count <= ar_count &&
            specialization_template_argument(pr.entity, count - 1).kind ==
                template_argument::kind_t::pack &&
            (count < ar_count ||
             specialization_template_argument(ar.entity, count - 1).kind !=
                 template_argument::kind_t::pack)) {
            uint32_t fixed = count - 1;
            for (uint32_t i = 0; i < fixed; i++) {
                const template_argument &x =
                    specialization_template_argument(pr.entity, i);
                const template_argument &y =
                    specialization_template_argument(ar.entity, i);
                if (x.kind == template_argument::kind_t::type) {
                    if (!deduce_type(x.type, y.type, deduced, set, exact))
                        return false;
                } else if (!deduce_argument(x, y, deduced, set)) {
                    return false;
                }
            }
            owned_array<template_argument> flat;
            for (uint32_t i = fixed; i < ar_count; i++) {
                const template_argument &y =
                    specialization_template_argument(ar.entity, i);
                if (y.kind == template_argument::kind_t::pack) {
                    for (uint32_t k = 0; k < y.count; k++)
                        flat.append(pack_arguments[y.value + k]);
                } else {
                    flat.append(y);
                }
            }
            template_argument y_pack = make_pack({flat.data(), flat.size()});
            const template_argument x_pack =
                specialization_template_argument(pr.entity, fixed);
            return deduce_pack_argument(x_pack, y_pack, deduced, set);
        }
        if (count != ar_count && !(ttp_defaulted && count == ttp_defaulted))
            return false;
        for (uint32_t i = 0; i < count; i++) {
            const template_argument &x =
                specialization_template_argument(pr.entity, i);
            const template_argument &y =
                specialization_template_argument(ar.entity, i);
            if (x.kind == template_argument::kind_t::type) {
                /* [temp.deduct.type]/5.1: an argument that is a dependent
                   member (ConstOrV<U, typename traits<U>::constexpr_type>)
                   is a non-deduced context: it is checked against the
                   concrete argument once U is deduced from the others */
                const struct type &xr = type_table[x.type.unqualified()];
                if (!matching_declaration && xr.kind == type::Kind::dependent &&
                    entity_table[xr.entity].kind ==
                        entity::Kind::dependent_member &&
                    !depends_on_template_parameter(y.type))
                    continue;
                if (!deduce_type(x.type, y.type, deduced, set, exact))
                    return false;
                continue;
            }
            /* /9: a pack's elements in turn, the pattern's own pack
               (Ts...) the rest */
            if (x.kind == template_argument::kind_t::pack) {
                if (y.kind != template_argument::kind_t::pack)
                    return false;
                /* partial ordering deduces from a dependent A as from any
                   other ([temp.deduct.partial]/8) */
                if (dependent && !ordering) {
                    /* the two declarations' pack expansions of the
                       parameter at the same position (Ts... and Us...) */
                    if (x.count != y.count)
                        return false;
                    for (uint32_t k = 0; k < x.count; k++) {
                        const template_argument &e =
                            pack_arguments[x.value + k];
                        const template_argument &f =
                            pack_arguments[y.value + k];
                        if (e.kind != f.kind)
                            return false;
                        if (e.kind == template_argument::kind_t::pack) {
                            if (e.count != f.count || e.value != f.value)
                                return false;
                            continue;
                        }
                        /* (a non-type element, a template parameter's
                           name among them: IS<k> for int... of IS, V8's
                           Module::InState<SourceTextModule, kFromState>) */
                        if (e.kind == template_argument::kind_t::value) {
                            if (!deduce_argument(e, f, deduced, set))
                                return false;
                            continue;
                        }
                        if (e.kind != template_argument::kind_t::type ||
                            !deduce_type(e.type, f.type, deduced, set, exact))
                            return false;
                    }
                    continue;
                }
                if (!deduce_pack_argument(x, y, deduced, set))
                    return false;
                continue;
            }
            if (!x.template_entity) {
                if (!(x == y))
                    return false;
                continue;
            }
            /* /5.3: "A non-type template argument ... in which a
               subexpression references a template parameter" is a
               non-deduced context */
            if (entity_table[x.template_entity].kind ==
                entity::Kind::dependent_value) {
                /* [temp.over.link]/5: two declarations' expressions
                   naming parameters are equivalent when their structures
                   are (expression_structure): the same entity */
                /* (in partial ordering it deduces nothing and is not
                   compared, [temp.deduct.partial]/5: libc++'s
                   swap(__bit_reference<_Cp>, __bit_reference<_Dp>) of
                   __bit_reference<_Cp, _Cp::__is_const>; matching a
                   partial specialization it is the same: the argument is
                   concrete, and substitute_specialization compares the
                   substituted expression, [temp.class.spec.match]/2: LLVM's
                   packed_endian_specific_integral<V, E, A, PickAlignment<V,
                   A>::value> against ScalarTraits<...<V, E, A>>) */
                if (exact && !ordering && !matching_partial &&
                    entity_table[x.template_entity].details().expression &&
                    y.template_entity != x.template_entity)
                    return false;
                /* (... and one naming a type parameter only, (T::v) against
                   true ? T::v : T::v: two structures, two entities; a type
                   parameter is its position there, so U::v of another
                   declaration is T::v) */
                if (exact && !ordering && !matching_partial &&
                    y.kind == template_argument::kind_t::value &&
                    y.template_entity &&
                    y.template_entity != x.template_entity &&
                    entity_table[y.template_entity].kind ==
                        entity::Kind::dependent_value &&
                    structured_dependent_value(x.template_entity) &&
                    structured_dependent_value(y.template_entity) &&
                    !same_dependent_structure(x.template_entity,
                                              y.template_entity))
                    return false;
                continue;
            }
            /* /8's TT<i>: a non-type parameter's value from A's (of the
               parameter's type: the template's parameter is the same) */
            uint64_t k = x.value;
            if (k >= deduced.size() || y.kind != x.kind)
                return false;
            /* [temp.deduct.type]/17: "if the type of i differs from the
               type of the corresponding template parameter of the template
               named by the enclosing simple-template-id, deduction fails";
               the parameters of a dependent type are deduced from the
               argument's ([temp.deduct.type]/13), cv-qualifiers ignored
               ([temp.param]/6) */
            if (x.kind == template_argument::kind_t::value &&
                x.type.unqualified() && y.type.unqualified()) {
                if (depends_on_template_parameter(x.type)) {
                    if (!deduce_type(x.type, y.type, deduced, set, exact))
                        return false;
                } else if (type_table[x.type.unqualified()].kind !=
                               type::Kind::placeholder &&
                           !(x.type.unqualified() == y.type.unqualified())) {
                    deduction_value_type_mismatches++;
                    return false;
                }
            }
            /* (an explicitly specified unscoped enumerator for a parameter
               of the enumeration that names an integral parameter of the
               template: substituted first, it is the promoted value
               ([temp.deduct]/2, [conv.prom]/4): LLVM's PointerSumType
               LookupOverload<N>) */
            if (set[k] && deduced[k].kind == template_argument::kind_t::value &&
                y.kind == template_argument::kind_t::value &&
                deduced[k].value == y.value && is_integral(y.type) &&
                unscoped_enumeration(deduced[k].type))
                continue;
            if (set[k] && !(deduced[k] == y))
                return false;
            deduced[k] = y;
            set[k] = true;
        }
        return true;
    }
    const struct type &ar = type_table[a.unqualified()];
    /* [temp.deduct.call]/4.1: a deduced A more cv-qualified than a vector
       argument, as a template parameter's above */
    bool more_qualified_vector =
        !exact &&
        (pr.kind == type::Kind::ext_vector || pr.kind == type::Kind::vector) &&
        !a.cv().without(p.cv());
    /* [temp.deduct.decl]/1 with [temp.deduct.type]/4: an explicit
       specialization's declared type is the template's with the arguments
       substituted, whose reference collapsing ([dcl.ref]/6) makes T&& an
       lvalue reference for T an lvalue reference (f(int&) for f(T&&)) */
    if ((matching_declaration || matching_funcaddr) &&
        pr.kind == type::Kind::rvalue_reference &&
        ar.kind == type::Kind::lvalue_reference && !p.cv() && !a.cv() &&
        type_table[pr.operand.unqualified()].kind ==
            type::Kind::template_parameter &&
        !pr.operand.cv())
        return deduce_type(pr.operand, a, deduced, set, exact);
    if (pr.kind != ar.kind || (p.cv() != a.cv() && !more_qualified_vector))
        return false;
    switch (pr.kind) {
    case type::Kind::pointer:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::pack_expansion:
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case type::Kind::pointer_to_member: {
        /* [temp.deduct.type]/8's T C::*, "T (C::*)()": C deduced from the
           class of A's, whose type is entity's */
        if (pr.entity) {
            if (pr.entity != ar.entity || pr.bound != ar.bound)
                return false;
        } else {
            qualified_type pc =
                qualified_type::make(type_index_in(pr.bound), cv_none);
            qualified_type ac =
                qualified_type::make(type_index_in(ar.bound), cv_none);
            if (ar.entity)
                ac = qualified_type::make(
                    entity_table[ar.entity].type.unqualified(), cv_none);
            if (!deduce_type(pc, ac, deduced, set, exact))
                return false;
        }
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    }
    case type::Kind::array:
        if (pr.entity && ar.entity && !pr.bound && !ar.bound &&
            !deduced.empty()) {
            /* [temp.deduct.partial]: a non-type template parameter in an
               array bound deduces from the other template's synthesized
               non-type parameter */
            auto i = static_cast<uint32_t>(entity_table[pr.entity].value);
            if (i >= deduced.size())
                return false;
            if (entity_table[pr.entity].type.unqualified() !=
                entity_table[ar.entity].type.unqualified())
                return false;
            if (set[i]) {
                if (deduced[i].kind != template_argument::kind_t::value ||
                    deduced[i].template_entity != ar.entity)
                    return false;
            } else {
                deduced[i].kind = template_argument::kind_t::value;
                deduced[i].template_entity = ar.entity;
                set[i] = true;
            }
        } else if (pr.entity && ar.entity && exact) {
            /* [temp.over.link]/7: the same parameter's position */
            if (entity_table[pr.entity].value !=
                    entity_table[ar.entity].value ||
                pr.bound != ar.bound)
                return false;
        } else if (pr.entity && pr.bound) {
            /* [temp.deduct.type]/5.3: an expression naming a parameter in
               an array bound is a non-deduced context */
            if (!ar.bound_known)
                return false;
        } else if (pr.entity) {
            /* [temp.deduct.type]/8's T[i]: i the bound of A's array,
               converted to the parameter's type; one it does not fit
               fails (clang: "cannot be narrowed") */
            if (!ar.bound_known || ar.entity ||
                !deduce_bound(pr.entity, ar.bound, deduced, set))
                return false;
        } else if (pr.bound_known != ar.bound_known || pr.bound != ar.bound ||
                   ar.entity) {
            return false;
        }
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case type::Kind::ext_vector:
        /* [ext:clang_ext_vector_type] T ext_vector_type(N): N deduced from
           A's element count, as T[N]'s bound ([temp.deduct.type]/8) */
        if (pr.entity && ar.entity) {
            /* [temp.deduct.partial]: N against the other template's own,
               not compared here */
            deduction_unknowns++;
            return false;
        }
        if (pr.entity) {
            if (!deduce_bound(pr.entity, ar.bound, deduced, set))
                return false;
        } else if (pr.bound != ar.bound || ar.entity) {
            return false;
        }
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case type::Kind::vector:
        /* [ext:gnu_vector_size] the element deduced, the count the same */
        if (pr.bound != ar.bound)
            return false;
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case type::Kind::function: {
        /* [temp.deduct.decl]/1: the declaration's noexcept-specifier is not
           deduced from: a template's, dependent, is known after the
           arguments are substituted (std::swap<J>'s) */
        if (pr.variadic != ar.variadic ||
            (pr.non_throwing != ar.non_throwing && !matching_declaration) ||
            pr.function_cv != ar.function_cv ||
            pr.function_ref != ar.function_ref)
            return false;
        checked_span<const qualified_type> pp =
            type_table.parameters(p.unqualified());
        checked_span<const qualified_type> ap =
            type_table.parameters(a.unqualified());
        /* [temp.deduct.type]/10: "if the parameter-declaration
           corresponding to P_i is a function parameter pack, then the type
           of its declarator-id is compared with each remaining parameter
           type in the parameter-type-list of A"; a pack not at the end is
           a non-deduced context ([temp.deduct.type]/5.7), and a pattern
           other than the pack's own name is not analysed */
        /* (matching a declaration, [temp.over.link]: position by position,
           a pack expansion against one wherever it is: emitOp(Opcode,
           const Tys &..., SourceInfo) defined outside its class) */
        bool packs_alike = exact && pr.parameter_count == ar.parameter_count;
        bool any_pack = false;
        for (uint32_t i = 0; packs_alike && i < pr.parameter_count; i++) {
            bool pp_pack = type_table[pp[i].unqualified()].kind ==
                           type::Kind::pack_expansion;
            bool ap_pack = type_table[ap[i].unqualified()].kind ==
                           type::Kind::pack_expansion;
            packs_alike = pp_pack == ap_pack;
            any_pack = any_pack || pp_pack;
        }
        if (packs_alike && any_pack) {
            if (!deduce_type(pr.operand, ar.operand, deduced, set, true))
                return false;
            for (uint32_t i = 0; i < pr.parameter_count; i++)
                if (!deduce_type(pp[i], ap[i], deduced, set, true))
                    return false;
            return true;
        }
        uint32_t fixed = pr.parameter_count;
        bool non_deduced_pack = false;
        for (uint32_t i = 0; i < pr.parameter_count; i++)
            if (type_table[pp[i].unqualified()].kind ==
                type::Kind::pack_expansion) {
                const struct type &name =
                    type_table[type_table[pp[i].unqualified()]
                                   .operand.unqualified()];
                if (i + 1 == pr.parameter_count &&
                    name.kind == type::Kind::dependent) {
                    /* [temp.deduct.type]/5: a trailing function parameter pack
                       whose pattern is a non-deduced context (e.g.
                       typename ForwardT<Args>::type...) does not participate in
                       deduction; the pack is supplied explicitly or empty. */
                    non_deduced_pack = true;
                    fixed = i;
                    continue;
                }
                if (i + 1 != pr.parameter_count ||
                    pack_pattern_parameter(
                        type_table[pp[i].unqualified()].operand) ==
                        entity_index{} ||
                    entity_table[pack_pattern_parameter(
                                     type_table[pp[i].unqualified()].operand)]
                            .value >= deduced.size()) {
                    deduction_unknowns++;
                    return false;
                }
                fixed = i;
            }
        if (fixed == pr.parameter_count) {
            if (pr.parameter_count > ar.parameter_count)
                return false;
            /* [temp.deduct.type]/10: "During partial ordering, if Ai was
               originally a function parameter pack: if P does not contain a
               function parameter type corresponding to Ai then Ai is
               ignored" */
            for (uint32_t i = pr.parameter_count; i < ar.parameter_count; i++) {
                if (!ordering || type_table[ap[i].unqualified()].kind !=
                                     type::Kind::pack_expansion)
                    return false;
                ordering->ignored_expansion = true;
            }
        } else if (ar.parameter_count < fixed) {
            return false;
        }
        if (!deduce_type(pr.operand, ar.operand, deduced, set, exact))
            return false;
        /* (a parameter that is no pack takes no expansion of A) */
        for (uint32_t i = 0; i < fixed; i++)
            if (type_table[ap[i].unqualified()].kind ==
                    type::Kind::pack_expansion ||
                !deduce_type(pp[i], ap[i], deduced, set, exact))
                return false;
        if (fixed != pr.parameter_count && !non_deduced_pack) {
            owned_array<template_argument> rest;
            qualified_type pattern =
                type_table[pp[fixed].unqualified()].operand;
            entity_index pack_parameter = pack_pattern_parameter(pattern);
            uint64_t pack_slot = entity_table[pack_parameter].value;
            bool bare = type_table[pattern.unqualified()].kind ==
                            type::Kind::template_parameter &&
                        !pattern.cv();
            for (uint32_t i = fixed; i < ar.parameter_count; i++) {
                template_argument element;
                const struct type &at = type_table[ap[i].unqualified()];
                if (!bare) {
                    /* [temp.deduct.type]/10: the pattern (const P&) is
                       compared with each remaining parameter type of A,
                       each comparison deducing one element of P */
                    if (at.kind == type::Kind::pack_expansion) {
                        deduction_unknowns++;
                        return false;
                    }
                    owned_array<template_argument> one;
                    owned_array<bool> one_set;
                    for (size_t k = 0; k < deduced.size(); k++) {
                        one.append(deduced[k]);
                        one_set.append(set[k]);
                    }
                    uint64_t slot = pack_slot;
                    one_set[slot] = false;
                    one[slot] = template_argument{};
                    if (!deduce_type(pattern, ap[i], one, one_set, exact) ||
                        !one_set[slot])
                        return false;
                    rest.append(one[slot]);
                    continue;
                }
                if (exact && ar.parameter_count == fixed + 1 &&
                    at.kind == type::Kind::pack_expansion &&
                    type_table[at.operand.unqualified()].kind ==
                        type::Kind::template_parameter &&
                    !at.operand.cv()) {
                    entity_index ae =
                        type_table[at.operand.unqualified()].entity;
                    element.kind = template_argument::kind_t::pack;
                    element.count = UINT32_MAX;
                    element.value = entity_table[ae].value;
                    element.template_entity = ae;
                } else {
                    element.type = ap[i];
                }
                rest.append(element);
            }
            template_argument pack = make_pack({rest.data(), rest.size()});
            if (set[pack_slot])
                return deduced[pack_slot] == pack;
            deduced[pack_slot] = pack;
            set[pack_slot] = true;
        }
        return true;
    }
    default:
        return false;
    }
}

/* the template parameter pack a function parameter pack's pattern names
   through references, pointers and cv (P in const P&...), or none */
entity_index
semantic_analysis::pack_pattern_parameter(qualified_type pattern) const
{
    for (;;) {
        const struct type &t = type_table[pattern.unqualified()];
        switch (t.kind) {
        case type::Kind::template_parameter:
            return t.entity;
        case type::Kind::lvalue_reference:
        case type::Kind::rvalue_reference:
        case type::Kind::pointer:
            pattern = t.operand;
            break;
        default:
            return entity_index{};
        }
    }
}

/* [temp.deduct.type]/8's T[i]: the value of the non-type
   template-parameter parameter deduced from an array's bound */
bool semantic_analysis::deduce_bound(entity_index parameter, uint64_t bound,
                                     owned_array<template_argument> &deduced,
                                     owned_array<bool> &set)
{
    uint64_t i = entity_table[parameter].value;
    qualified_type to = entity_table[parameter].type;
    if (i >= deduced.size())
        return false;
    /* [temp.deduct.type]/20: "the type of the value is std::size_t" for
       "the type of a non-type template-parameter that is a type
       template-parameter T" (T i in T[i]): T is deduced as the array
       bound's type, std::size_t ([dcl.array]/1) */
    const struct type declared = type_table[to.unqualified()];
    if (declared.kind == type::Kind::template_parameter) {
        auto t = static_cast<uint32_t>(entity_table[declared.entity].value);
        if (t >= deduced.size())
            return false;
        qualified_type size_type = qualified_type::make(
            type_table.fundamental(fundamental_type::unsigned_long_int),
            cv_none);
        /* (T already deduced from elsewhere, as int from b({1, 2, 3})
           in clang's SemaTemplate/deduction.cpp: the bound converts to it) */
        if (set[t]) {
            to = deduced[t].type;
        } else {
            deduced[t].type = size_type;
            set[t] = true;
            to = size_type;
        }
    }
    if (!is_integral(to))
        return false;
    const implementation_defined_behavior &b = tokens.files.behavior;
    fundamental_type f = fundamental_of(to);
    uint32_t width = fundamental_type_width(b, f);
    if (fundamental_type_is_signed(b, f))
        width--;
    if (f == fundamental_type::bool_)
        width = 1;
    if (width < 64 && bound >> width)
        return false;
    template_argument value;
    value.kind = template_argument::kind_t::value;
    value.type = qualified_type::make(to.unqualified(), cv_none);
    value.value = bound;
    if (set[i] && !(deduced[i] == value))
        return false;
    deduced[i] = value;
    set[i] = true;
    return true;
}

/*
 * [temp.deduct]/1: "When a function template specialization is referenced,
 * all of the template arguments shall have values.  The values can be
 * explicitly specified or, in some cases, be deduced from the use or
 * obtained from default template-arguments."  [temp.deduct.call]: from a
 * call's arguments.  No rules yet.
 */
/* a P and A (adjusted, [temp.deduct.call]/2-3) that deduce_type does not
   match but that /4 may still: A of a class type or a pointer to one
   (/4.3, a derived class), a pointer to a function (/4.2's function
   pointer conversion), P a pointer to a pointer (/4.2's qualification
   conversion of more than one level), P of a kind deduce_type has no
   rules for */
static bool deduction_may_succeed(const types &table, qualified_type p,
                                  qualified_type a)
{
    const struct type &ar = table[a.unqualified()];
    const struct type &pr = table[p.unqualified()];
    /* (/4.3 needs P a class, a simple-template-id, or a pointer to one;
       /4.2 a pointer P for a pointer A) */
    if (ar.kind == type::Kind::class_type)
        return pr.kind == type::Kind::dependent;
    if (ar.kind == type::Kind::dependent)
        return true;
    /* [temp.deduct.call]/4.3: only a class (or a pointer to one) has a
       base to deduce from: P a template-id never matches an array, a
       function (std::fixed against const basic_string<C, T, A>&) or a
       scalar A */
    if (pr.kind == type::Kind::dependent &&
        (ar.kind == type::Kind::array || ar.kind == type::Kind::function ||
         ar.kind == type::Kind::fundamental ||
         ar.kind == type::Kind::enumeration || is_vector_kind(ar.kind)))
        return false;
    if (ar.kind == type::Kind::pointer) {
        type::Kind k = table[ar.operand.unqualified()].kind;
        /* (nor a pointer to a template-id, or to a const or volatile T, a
           function's address: a function type has no cv-qualifiers) */
        if (k == type::Kind::function && pr.kind == type::Kind::pointer) {
            type::Kind pointee = table[pr.operand.unqualified()].kind;
            if (pointee == type::Kind::dependent ||
                (pointee == type::Kind::template_parameter && pr.operand.cv()))
                return false;
        }
        /* (a pointer to a function of another parameter count, neither
           variadic nor with a pack: R (*)() against Ad (*)(const M &),
           clang's makeMatcherAutoMarshall overloads) */
        if (k == type::Kind::function && pr.kind == type::Kind::pointer &&
            table[pr.operand.unqualified()].kind == type::Kind::function) {
            const struct type &pf = table[pr.operand.unqualified()];
            const struct type &af = table[ar.operand.unqualified()];
            bool pack = false;
            for (qualified_type x : table.parameters(pr.operand.unqualified()))
                pack |=
                    table[x.unqualified()].kind == type::Kind::pack_expansion;
            if (!pack && !pf.variadic && !af.variadic &&
                pf.parameter_count != af.parameter_count)
                return false;
        }
        /* (a T** never matches a pointer to a class or function: no
           conversion adds a level of pointer) */
        if ((k == type::Kind::class_type || k == type::Kind::function ||
             k == type::Kind::dependent) &&
            pr.kind == type::Kind::pointer &&
            table[pr.operand.unqualified()].kind == type::Kind::pointer)
            return false;
        /* (a T* that does not deduce from a class or function pointer: a T
           deduced otherwise elsewhere, no base to try) */
        if ((k == type::Kind::class_type || k == type::Kind::function) &&
            pr.kind == type::Kind::pointer &&
            table[pr.operand.unqualified()].kind ==
                type::Kind::template_parameter)
            return false;
        if (k == type::Kind::class_type || k == type::Kind::function ||
            k == type::Kind::dependent)
            return pr.kind == type::Kind::pointer ||
                   pr.kind == type::Kind::dependent;
    }
    switch (pr.kind) {
    case type::Kind::template_parameter:
    case type::Kind::fundamental:
    case type::Kind::enumeration:
    case type::Kind::array:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::bit_int:
    case type::Kind::ext_vector:
    case type::Kind::vector:
        return false;
    case type::Kind::pointer_to_member: {
        /* (no conversion makes a pointer to member of another type) */
        if (ar.kind == type::Kind::dependent)
            return true;
        if (ar.kind != type::Kind::pointer_to_member)
            return false;
        /* [temp.deduct.call]/4.2: only a function pointer conversion (a
           noexcept member function) or a qualification conversion (a data
           member) can make A match P: a member function that may throw
           and did not deduce never does (V8's GenericTemporalToString
           overloads by the member function's return type) */
        const struct type &member = table[ar.operand.unqualified()];
        return member.kind != type::Kind::function || member.non_throwing;
    }
    case type::Kind::pointer: {
        /* (A with fewer levels of pointers than P never matches it) */
        qualified_type x = p, y = a;
        while (table[x.unqualified()].kind == type::Kind::pointer &&
               table[y.unqualified()].kind == type::Kind::pointer) {
            x = table[x.unqualified()].operand;
            y = table[y.unqualified()].operand;
        }
        if (table[x.unqualified()].kind == type::Kind::pointer) {
            type::Kind k = table[y.unqualified()].kind;
            return k == type::Kind::class_type || k == type::Kind::dependent ||
                   k == type::Kind::function;
        }
        type::Kind k = table[pr.operand.unqualified()].kind;
        return k != type::Kind::template_parameter &&
               k != type::Kind::fundamental && k != type::Kind::enumeration;
    }
    default:
        return true;
    }
}

/* to = from: the deduced values and which are set, saved before a match
   that may fail partway */
template <typename T>
static void copy_deduction(const owned_array<T> &from,
                           const owned_array<bool> &from_set,
                           owned_array<T> &to, owned_array<bool> &to_set)
{
    to.clear();
    to_set.clear();
    for (uint32_t k = 0; k < from.size(); k++) {
        to.append(from[k]);
        to_set.append(from_set[k]);
    }
}

/* [temp.deduct.call]/4.2, [conv.qual]/3: the pointer type A with the
   cv-qualifiers P has below its top level added, where each level above
   an added one (but the top) is const in the result; none when A is no
   such pointer or nothing is added */
qualified_type semantic_analysis::qualified_argument(qualified_type p,
                                                     qualified_type a)
{
    owned_array<qualified_type> levels;
    owned_array<Qualifiers> cvs;
    bool added = false, constant = true;
    qualified_type x = p, y = a;
    while (type_table[x.unqualified()].kind == type::Kind::pointer &&
           type_table[y.unqualified()].kind == type::Kind::pointer) {
        x = type_table[x.unqualified()].operand;
        y = type_table[y.unqualified()].operand;
        Qualifiers cv = y.cv() | x.cv();
        if (cv != y.cv()) {
            if (!constant)
                return {};
            added = true;
        }
        constant = constant && cv.has(cv_const);
        cvs.append(cv);
    }
    /* (pointers to functions, whose type takes no cv-qualifiers, are not
       ordered after it yet: left refused) */
    if (!added || cvs.size() < 2 ||
        type_table[y.unqualified()].kind == type::Kind::function)
        return {};
    qualified_type t = qualified_type::make(y.unqualified(), cvs.back());
    for (size_t i = cvs.size(); i-- > 0;) {
        Qualifiers cv = a.cv();
        if (i)
            cv = cvs[i - 1];
        t = qualified_type::make(type_table.pointer_to(t), cv);
    }
    return t;
}

/* [temp.deduct.call]/4.3: "If P is a class and P has the form
   simple-template-id, then the transformed A can be a derived class D of
   the deduced A." The same alternative applies to pointers to these
   classes. /5: "If there is more than one possible deduced A, the type
   deduction fails." */
int semantic_analysis::deduce_from_base(qualified_type p, qualified_type a,
                                        owned_array<template_argument> &deduced,
                                        owned_array<bool> &set)
{
    const struct type &parameter = type_table[p.unqualified()];
    const struct type &argument = type_table[a.unqualified()];
    if (parameter.kind == type::Kind::pointer &&
        argument.kind == type::Kind::pointer) {
        p = parameter.operand;
        a = argument.operand;
    }
    const struct type &pr = type_table[p.unqualified()];
    const struct type &ar = type_table[a.unqualified()];
    if (pr.kind != type::Kind::dependent ||
        !entity_table[pr.entity].instantiation)
        return -1;
    /* (an arithmetic, vector, enumeration, pointer or pointer-to-member A
       is no class, nor derived from one. The one pointer level allowed by /4.3
       has already been removed. */
    if (ar.kind == type::Kind::fundamental ||
        ar.kind == type::Kind::enumeration || ar.kind == type::Kind::pointer ||
        ar.kind == type::Kind::pointer_to_member || is_vector_kind(ar.kind))
        return 0;
    if (ar.kind != type::Kind::class_type)
        return -1;
    /* (a class declared and not defined is no derived class here; a
       specialization's bases are known once it is complete,
       [temp.deduct.call]/4.3 looking for one) */
    entity_index argument_class = ar.entity;
    if (!entity_table[argument_class].defined &&
        entity_table[argument_class].instantiation)
        require_complete(argument_class);
    const entity &x = entity_table[argument_class];
    if (!x.defined) {
        if (!x.instantiation && !x.details().size)
            return 0;
        return -1;
    }
    int found = 0;
    owned_array<template_argument> result;
    owned_array<bool> result_set;
    for (entity_index base : bases_of(x)) {
        qualified_type b =
            qualified_type::make(entity_table[base].type.unqualified(), a.cv());
        /* each attempt, direct or through b's bases, starts from the
           values before it: a failed match may have set some */
        owned_array<template_argument> values;
        owned_array<bool> given;
        copy_deduction(deduced, set, values, given);
        uint32_t unknowns = deduction_unknowns;
        int r = 1;
        if (!deduce_type(p, b, values, given)) {
            if (deduction_unknowns != unknowns)
                return -1;
            copy_deduction(deduced, set, values, given);
            r = deduce_from_base(p, b, values, given);
        }
        if (r < 0)
            return -1;
        if (!r)
            continue;
        if (found) {
            for (uint32_t k = 0; k < values.size(); k++)
                if (given[k] != result_set[k] ||
                    (given[k] && !(values[k] == result[k])))
                    return 0;
            continue;
        }
        found = 1;
        copy_deduction(values, given, result, result_set);
    }
    if (found)
        copy_deduction(result, result_set, deduced, set);
    return found;
}

/* [temp.deduct.call]/3: "A forwarding reference is an rvalue reference to a
   cv-unqualified template parameter that does not represent a template
   parameter of a class template (during class template argument
   deduction ([over.match.class.deduct]))": whether the template parameter
   type t is a parameter of the class template of an implicit guide */
bool semantic_analysis::class_parameter_of_guide(qualified_type t) const
{
    const struct type &r = type_table[t.unqualified()];
    if (r.kind != type::Kind::template_parameter)
        return false;
    const entity &e = entity_table[r.entity];
    if (!e.template_record ||
        e.template_record.number() > function_templates.size())
        return false;
    const function_template &guide = function_templates[e.template_record];
    if (!guide.implicit_guide)
        return false;
    return e.value < function_templates[guide.guide_of].parameter_count;
}

/* [temp.deduct.call]/2-3: the P and A deduce_type compares, for a
   parameter of type p and an argument of type a and value category c */
void semantic_analysis::adjust_call_deduction(qualified_type &p,
                                              qualified_type &a,
                                              value_category c)
{
    const struct type argument = type_table[a.unqualified()];
    const struct type pr = type_table[p.unqualified()];
    if (pr.kind == type::Kind::rvalue_reference &&
        type_table[pr.operand.unqualified()].kind ==
            type::Kind::template_parameter &&
        !pr.operand.cv() && c == value_category::lvalue &&
        !class_parameter_of_guide(pr.operand)) {
        /* [temp.deduct.call]/3: "A forwarding reference is an rvalue
           reference to a cv-unqualified template parameter ... If P
           is a forwarding reference and the argument is an lvalue,
           the type "lvalue reference to A" is used in place of A for
           type deduction." */
        p = pr.operand;
        a = qualified_type::make(type_table.lvalue_reference_to(a), cv_none);
    } else if (pr.kind == type::Kind::lvalue_reference ||
               pr.kind == type::Kind::rvalue_reference) {
        /* /3: "If P is a reference type, the type referred to by P is
           used for type deduction." */
        p = pr.operand;
    } else {
        /* /2: "If P is not a reference type: If A is an array type,
           the pointer type produced by the array-to-pointer standard
           conversion is used in place of A for type deduction;
           otherwise, If A is a function type, the pointer type
           produced by the function-to-pointer standard conversion is
           used in place of A for type deduction; otherwise, If A is a
           cv-qualified type, the top-level cv-qualifiers of A's type
           are ignored for type deduction."  /3: "If P is a
           cv-qualified type, the top-level cv-qualifiers of P's type
           are ignored" */
        if (argument.kind == type::Kind::array)
            a = qualified_type::make(type_table.pointer_to(argument.operand),
                                     cv_none);
        else if (argument.kind == type::Kind::function)
            a = qualified_type::make(type_table.pointer_to(a), cv_none);
        else
            a = qualified_type::make(a.unqualified(), cv_none);
        p = qualified_type::make(p.unqualified(), cv_none);
    }
}

/* the template parameter pack of ft that P names, found by deducing A
   against it alone: wanted if it names that one or no pack */
uint32_t semantic_analysis::pattern_pack(const function_template &ft,
                                         qualified_type p, qualified_type a,
                                         size_t count, uint32_t wanted)
{
    owned_array<template_argument> values;
    owned_array<bool> set;
    for (size_t i = 0; i < count; i++) {
        values.append(template_argument());
        set.append(false);
    }
    if (!deduce_type(p, a, values, set) || (wanted < count && set[wanted]))
        return wanted;
    for (uint32_t i = 0; i < count && i < ft.parameter_count; i++)
        if (set[i] && template_parameter_is_pack(ft.first_parameter + i))
            return i;
    return wanted;
}

/*
 * [temp.deduct.call]/1: "If removing references and cv-qualifiers from P
 * gives std::initializer_list<P'> or P'[N] for some P' and N and the
 * argument is a non-empty initializer list ([dcl.init.list]), then
 * deduction is performed instead for each element of the initializer list
 * independently, taking P' as separate function template parameter types
 * P'i and the ith initializer element as the corresponding argument.  In
 * the P'[N] case, if N is a non-type template parameter, N is deduced from
 * the length of the initializer list."  Otherwise a non-deduced context.
 */
int semantic_analysis::deduce_from_braced_list(
    qualified_type p, const expression_meaning &m,
    owned_array<template_argument> &deduced, owned_array<bool> &set,
    uint32_t first_deducible, bool &unknown)
{
    unknown = false;
    const struct type *pt = &type_table[p.unqualified()];
    if (pt->kind == type::Kind::lvalue_reference ||
        pt->kind == type::Kind::rvalue_reference)
        pt = &type_table[pt->operand.unqualified()];
    const struct type pr = *pt;
    qualified_type element;
    bool bound_parameter = false;
    if (pr.kind == type::Kind::dependent &&
        entity_table[pr.entity].instantiation) {
        entity_index t = specialized_template(pr.entity);
        if (!named(t, "initializer_list") ||
            !std_namespace(entity_table[t].enclosing) ||
            specialization_argument_count(pr.entity) != 1)
            return 0;
        const template_argument &x =
            specialization_template_argument(pr.entity, 0);
        if (x.kind != template_argument::kind_t::type)
            return 0;
        element = x.type;
    } else if (pr.kind == type::Kind::array) {
        element = pr.operand;
        bound_parameter = pr.entity && !pr.bound;
    } else {
        return 0;
    }
    /* an empty list deduces nothing: the parameter is initialized from
       it, T not deduced elsewhere is an error of the call */
    if (m.braced_count == 0)
        return 0;
    /* /1: an element type of explicitly specified parameters alone
       ([temp.arg.explicit]/7) deduces nothing from the elements: each
       needs only an implicit conversion to it ([over.ics.list]/6) */
    bool converted = !depends_on_parameter_from(element, first_deducible);
    /* (a specified element type is not substituted here: the call's
       initialization checks those) */
    bool concrete =
        pr.kind == type::Kind::array && !depends_on_parameter_from(element, 0);
    uint32_t elements = m.braced_count;
    for (uint32_t k = 0; k < elements; k++) {
        const expression_meaning &e = braced_elements[m.braced_first + k];
        if (converted) {
            if (concrete && e.node &&
                implicit_conversion_sequence(e, element, true).kind ==
                    conversion_sequence::form::bad)
                return -1;
            continue;
        }
        qualified_type pp = element;
        qualified_type a = e.type;
        const struct type ar = type_table[a.unqualified()];
        if (!e.node && ar.kind == type::Kind::none) {
            /* [temp.deduct.type]/5.6: a nested list is non-deduced unless
               P' is itself std::initializer_list or an array, which is
               not analysed */
            const struct type er = type_table[element.unqualified()];
            if (er.kind == type::Kind::array ||
                (er.kind == type::Kind::dependent &&
                 entity_table[er.entity].instantiation)) {
                unknown = true;
                return 0;
            }
            continue;
        }
        if (ar.kind == type::Kind::none || ar.kind == type::Kind::placeholder ||
            ar.kind == type::Kind::dependent) {
            unknown = true;
            return 0;
        }
        adjust_call_deduction(pp, a, e.category);
        uint32_t unknowns = deduction_unknowns;
        if (!deduce_type(pp, a, deduced, set)) {
            if (deduction_unknowns != unknowns) {
                unknown = true;
                return 0;
            }
            return -1;
        }
    }
    /* a specified N is not deduced from the length: the list may be
       shorter */
    if (bound_parameter && entity_table[pr.entity].value >= first_deducible &&
        !deduce_bound(pr.entity, m.braced_count, deduced, set))
        return -1;
    return 1;
}

/*
 * The parameters a function parameter pack of pattern T, const T &, T & or
 * T && expands to when T is the last template parameter, a pack that the
 * explicit template arguments give from its position on: one parameter of
 * each element's type.  False for any other pattern or pack.
 */
bool semantic_analysis::explicit_pack_parameters(
    const function_template &ft, qualified_type expansion,
    const owned_array<template_argument> &explicit_arguments,
    owned_array<qualified_type> &parameters)
{
    qualified_type pattern = type_table[expansion.unqualified()].operand;
    const struct type &outer = type_table[pattern.unqualified()];
    bool lvalue = outer.kind == type::Kind::lvalue_reference;
    bool rvalue = outer.kind == type::Kind::rvalue_reference;
    qualified_type named = pattern;
    if (lvalue || rvalue)
        named = outer.operand;
    const struct type &t = type_table[named.unqualified()];
    if (t.kind != type::Kind::template_parameter || !t.entity ||
        !ft.parameter_count)
        return false;
    uint32_t pack = ft.parameter_count - 1;
    if (entity_table[t.entity].value != pack ||
        !template_parameter_is_pack(ft.first_parameter + pack) ||
        explicit_arguments.size() <= pack)
        return false;
    for (size_t j = pack; j < explicit_arguments.size(); j++) {
        const template_argument &a = explicit_arguments[j];
        if (a.kind != template_argument::kind_t::type)
            return false;
        qualified_type element = add_cv(a.type, named.cv());
        if (lvalue)
            element = qualified_type::make(
                type_table.lvalue_reference_to(element), cv_none);
        else if (rvalue)
            element = qualified_type::make(
                type_table.rvalue_reference_to(element), cv_none);
        parameters.append(element);
    }
    return true;
}

analysis_result semantic_analysis::deduce_from_call(
    SyntaxRef at, template_ref function_template,
    checked_span<const expression_meaning> arguments,
    owned_array<template_argument> &deduced, optional<bool &> failed)
{
    auto count = static_cast<uint32_t>(arguments.size());
    if (failed)
        failed.value() = false;
    const struct function_template &ft = function_templates[function_template];
    qualified_type type = entity_table[ft.entity].type;
    const struct type f = type_table[type.unqualified()];
    /* [temp.deduct.call]/1: "When a function parameter pack appears in a
       non-deduced context ([temp.deduct.type]), the type of that pack is
       never deduced", as one before the last parameter does
       ([temp.deduct.type]/5.7); [temp.arg.explicit]/4 makes a pack not
       otherwise deduced empty: with no explicit arguments it takes none of
       the call's, so the parameters are those without it */
    owned_array<qualified_type> parameters;
    {
        checked_span<const qualified_type> declared =
            type_table.parameters(type.unqualified());
        for (uint32_t i = 0; i < f.parameter_count; i++) {
            if (i + 1 < f.parameter_count &&
                type_table[declared[i].unqualified()].kind ==
                    type::Kind::pack_expansion) {
                /* [temp.arg.explicit]/9 with /4: explicit arguments
                   that give the last template parameter's pack whole
                   make the parameters it expands to, of types that
                   deduce nothing (emitOp<uint32_t>(Op, A0, L) of
                   emitOp(Opcode, const Tys &..., SourceInfo): clang's
                   Opcodes.inc) */
                if (!f.variadic && !deduced.empty() &&
                    explicit_pack_parameters(ft, declared[i], deduced,
                                             parameters))
                    continue;
                if (!deduced.empty() || f.variadic)
                    return not_supported_because(
                        at, "temp.deduct.call",
                        "a function parameter pack not last, with explicit "
                        "arguments or an ellipsis");
                continue;
            }
            parameters.append(declared[i]);
        }
    }
    auto parameter_count = static_cast<uint32_t>(parameters.size());
    /* [temp.deduct.call]/1: "For a function parameter pack that occurs at
       the end of the parameter-declaration-list, deduction is performed
       for each remaining argument of the call, taking the type P of the
       declarator-id of the function parameter pack as the corresponding
       function template parameter type.  Each deduction deduces template
       arguments for subsequent positions in the template parameter packs
       expanded by the function parameter pack." */
    uint32_t fixed = parameter_count;
    if (fixed && type_table[parameters[fixed - 1].unqualified()].kind ==
                     type::Kind::pack_expansion)
        fixed--;
    /* [dcl.fct]/3's ellipsis: the arguments after the parameters match
       it, and deduce nothing ([temp.deduct.call]/1 for each parameter) */
    if (f.variadic && fixed != parameter_count)
        return not_supported_because(at, "temp.deduct.call",
                                     "a function pack before the end of a "
                                     "variadic function's parameters");
    if (count + ft.default_arguments < fixed ||
        (fixed == parameter_count && count > fixed && !f.variadic)) {
        /* [over.match.viable]/2: a template of another number of
           parameters, less those with a default argument, cannot be
           called with these arguments */
        if (!failed)
            return not_supported_because(at, "temp.deduct.call",
                                         "a call with an unsuitable number of "
                                         "arguments for the template");
        failed.value() = true;
        return analysis_result::well_formed;
    }
    /* the first template parameter pack, wherever it is ([temp.param]/14:
       the parameters after it deduced or with defaults) */
    uint32_t pack = ft.parameter_count;
    for (uint32_t i = ft.parameter_count; i-- > 0;)
        if (template_parameter_is_pack(ft.first_parameter + i))
            pack = i;
    /* [temp.arg.explicit]/3: "A template argument list may be specified
       when referring to a specialization of a function template"; /6:
       "The template argument list shall not specify more
       template-arguments than there are corresponding
       template-parameters" (clang: no candidate) */
    auto specified = static_cast<uint32_t>(deduced.size());
    /* /9: those from a trailing pack's position on its elements (the
       parameters after the pack are not specified: [temp.param]/14 they
       are deduced or have defaults); when a function parameter pack
       would extend the sequence by deduction, refused */
    uint32_t given = specified;
    /* (a later template pack takes the function parameter pack: the
       first one's elements are the specified ones alone) */
    bool later_pack = false;
    for (uint32_t i = pack + 1; i < ft.parameter_count; i++)
        later_pack =
            later_pack || template_parameter_is_pack(ft.first_parameter + i);
    /* ... or its elements number the call's arguments: the pack is
       the specified ones, and none is left to extend it by */
    bool pack_covered = fixed != parameter_count && !f.variadic &&
                        count >= fixed && count - fixed == specified - pack;
    if (pack == ft.parameter_count && specified > ft.parameter_count) {
        if (!failed)
            return not_supported_because(
                at, "temp.arg.explicit",
                "more explicit template arguments than template parameters");
        failed.value() = true;
        return analysis_result::well_formed;
    }
    if (pack < ft.parameter_count && specified > pack &&
        (fixed == parameter_count || later_pack || pack_covered))
        given = pack;
    /* [temp.arg.explicit]/9: "Template argument deduction can extend the
       sequence of template arguments corresponding to a template parameter
       pack, even when the sequence contains explicitly specified template
       arguments": the explicit elements first, the function parameter
       pack's further arguments deduce the rest (f<int*, float*>(0, 0, 0)) */
    uint32_t explicit_prefix = 0;
    if (given > pack && given == specified && specified > pack &&
        fixed != parameter_count && !later_pack && !pack_covered &&
        pack + 1 == ft.parameter_count) {
        explicit_prefix = specified - pack;
        given = pack;
    }
    if (given > ft.parameter_count || given > pack)
        return not_supported_because(
            at, "temp.arg.explicit",
            "explicit template arguments reaching past the pack or parameters");
    owned_array<template_argument> values;
    owned_array<bool> set;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        template_argument v;
        if (i < given)
            v = deduced[i];
        values.append(v);
        set.append(i < given);
    }
    if (given < specified && !explicit_prefix) {
        values[pack] = make_pack({&deduced[pack], specified - pack});
        set[pack] = true;
    }
    /* A specified pack occupies one template parameter, regardless of
       the number of explicit arguments it takes. */
    uint32_t first_deducible = given + (given < specified);
    if (explicit_prefix)
        first_deducible = pack;
    /* [temp.deduct.call]/1: the function parameter pack's elements deduce
       the template pack its pattern names: when explicit arguments filled
       the first pack ([temp.arg.explicit]/9, template<auto... A, class...
       B> f(B&&...)), the next one */
    uint32_t fpack = pack;
    if (given < specified && later_pack)
        for (uint32_t i = pack + 1; i < ft.parameter_count; i++)
            if (template_parameter_is_pack(ft.first_parameter + i)) {
                fpack = i;
                break;
            }
    /* [temp.variadic]/5: the pattern of the function parameter pack says
       which template parameter pack it expands, which need not be the
       first (template<class... T, class... A> f(L<T...> *, A...)) */
    if (fixed != parameter_count) {
        qualified_type pattern =
            type_table[parameters[fixed].unqualified()].operand;
        for (uint32_t i = ft.parameter_count; i > first_deducible; i--)
            if (template_parameter_is_pack(ft.first_parameter + i - 1) &&
                depends_on_parameter_from(pattern, i - 1) &&
                !depends_on_parameter_from(pattern, i)) {
                fpack = i - 1;
                break;
            }
    }
    owned_array<template_argument> elements;
    for (uint32_t j = 0; j < explicit_prefix; j++)
        elements.append(deduced[pack + j]);
    if (f.variadic && count > fixed)
        count = fixed;
    for (uint32_t i = 0; i < count; i++) {
        /* (the arguments of the explicit elements convert, they deduce
           nothing) */
        if (i >= fixed && i - fixed < explicit_prefix)
            continue;
        /* (the arguments past the parameters are the trailing pack's) */
        qualified_type p;
        if (i < fixed)
            p = parameters[i];
        else
            p = type_table[parameters[fixed].unqualified()].operand;
        /* /7: "Implicit conversions will be performed on a function
           argument to convert it to the type of the corresponding function
           parameter if the parameter type contains no template-parameters
           that participate in template argument deduction", which those
           explicitly specified do not */
        /* [temp.deduct.call]/1, [temp.deduct.type]/4 note: if P contains no
           template-parameters from first_deducible on in deduced contexts, no
           deduction is done for it (for a function parameter pack whose pack
           parameter is not yet deduced, skip only when it names no parameter) */
        if (!depends_on_parameter_from(p, first_deducible) ||
            ((i < fixed || (fpack < ft.parameter_count && set[fpack])) &&
             !deduces_parameter_from(p, first_deducible)))
            continue;
        if (arguments[i].overload_name) {
            /* [temp.deduct.call]/6: an overload set as the argument of a
               parameter of function or function pointer type */
            if (i >= fixed)
                return not_supported_because(
                    at, "temp.deduct.call",
                    "an overload set argument for a function parameter pack");
            VTRY(r, deduce_from_overload_set(at, p, arguments[i], values, set,
                                             failed));
            if (failed && failed.value())
                return analysis_result::well_formed;
            continue;
        }
        if (arguments[i].braced_known) {
            bool unknown = false;
            int found = deduce_from_braced_list(p, arguments[i], values, set,
                                                first_deducible, unknown);
            if (unknown || (found && i >= fixed))
                return not_supported_because(
                    at, "temp.deduct.call",
                    "an unhandled braced-list argument in deduction");
            if (found < 0) {
                if (!failed)
                    return not_supported_because(
                        at, "temp.deduct.call",
                        "a braced-list argument that fails deduction");
                failed.value() = true;
                return analysis_result::well_formed;
            }
            continue;
        }
        qualified_type a = arguments[i].type;
        const struct type ar = type_table[a.unqualified()];
        if (!arguments[i].node && ar.kind == type::Kind::none)
            /* [temp.deduct.call]/1, [temp.deduct.type]/5.6: a
               braced-init-list is a non-deduced context when P is not
               std::initializer_list or an array */
            continue;
        if (ar.kind == type::Kind::none || ar.kind == type::Kind::placeholder ||
            ar.kind == type::Kind::dependent)
            return not_supported_because(at, "temp.deduct.call",
                                         "an argument of no, placeholder or "
                                         "dependent type in deduction");
        bool reference =
            type_table[p.unqualified()].kind == type::Kind::lvalue_reference ||
            type_table[p.unqualified()].kind == type::Kind::rvalue_reference;
        /* [over.match.class.deduct]/1.1, [temp.deduct.call]/3: the T&& of
           an implicit guide, T a parameter of the class template, is no
           forwarding reference: T is deduced from the argument's type, and
           an lvalue cannot bind to the Error&& that results ([dcl.init.ref]
           /5.4), so the guide is no candidate (and the class it would name
           is not instantiated) */
        if (failed && reference &&
            type_table[p.unqualified()].kind == type::Kind::rvalue_reference &&
            type_table[type_table[p.unqualified()].operand.unqualified()]
                    .kind == type::Kind::template_parameter &&
            !type_table[p.unqualified()].operand.cv() &&
            arguments[i].category == value_category::lvalue &&
            type_table[a.unqualified()].kind != type::Kind::function &&
            class_parameter_of_guide(type_table[p.unqualified()].operand)) {
            guide_lvalue_rejections++;
            failed.value() = true;
            return analysis_result::well_formed;
        }
        adjust_call_deduction(p, a, arguments[i].category);
        /* [temp.deduct.call]/4.1: "the transformed A can be more
           cv-qualified than the deduced A": an array's cv-qualifiers are its
           elements' ([basic.type.qualifier]/3), which the match below
           compares as types */
        if (reference &&
            type_table[p.unqualified()].kind == type::Kind::array &&
            type_table[a.unqualified()].kind == type::Kind::array &&
            !cv_of(type_table, a).without(cv_of(type_table, p)))
            a = add_cv(a, cv_of(type_table, p));
        /* a parameter that does not match: deduction fails, which
           overload resolution of the function templates of the name and
           its other functions decides; neither is analysed yet */
        uint32_t unknowns = deduction_unknowns;
        uint32_t mismatches = deduction_value_type_mismatches;
        if (i < fixed) {
            owned_array<template_argument> before;
            owned_array<bool> before_set;
            copy_deduction(values, set, before, before_set);
            if (deduce_type(p, a, values, set))
                continue;
            if (deduction_unknowns != unknowns)
                return not_supported_because(
                    at, "temp.deduct.type",
                    "a call argument whose deduction against the parameter is "
                    "unknown");
            copy_deduction(before, before_set, values, set);
            if (qualified_argument(p, a).bits &&
                deduce_type(p, qualified_argument(p, a), values, set))
                continue;
            copy_deduction(before, before_set, values, set);
            /* [temp.deduct.call]/4.2: "The transformed A can be another
               pointer or pointer-to-member type that can be converted to
               the deduced A via a function pointer conversion"
               ([conv.fctptr]): a pointer to a noexcept function (glibc's
               strtof) against N (*)(const char *, char **) */
            qualified_type throwing = throwing_function_pointer(a);
            if (throwing.bits && deduce_type(p, throwing, values, set))
                continue;
            copy_deduction(before, before_set, values, set);
            int base = deduce_from_base(p, a, values, set);
            if (base > 0)
                continue;
            /* [temp.over]/1: "If, for a given function template, argument
               deduction fails or the synthesized function template
               specialization would be ill-formed, no such function is
               added to the set of candidate functions for that template" */
            if (!failed && deduction_value_type_mismatches != mismatches)
                return ill_formed(at,
                                  "the type of a non-type template argument "
                                  "differs from its parameter's, so deduction "
                                  "fails",
                                  "temp.deduct.type");
            if (!failed ||
                (base < 0 && deduction_may_succeed(type_table, p, a)))
                return not_supported_because(at, "temp.deduct.call",
                                             "a call argument that does not "
                                             "deduce against its parameter");
            failed.value() = true;
            return analysis_result::well_formed;
        }
        /* (a template with several packs, <class... T, class... Args>:
           the one the pattern names, deducing it into nothing) */
        if (elements.empty() && later_pack)
            fpack = pattern_pack(ft, p, a, values.size(), fpack);
        /* the pack's next element, the other parameters the pattern names
           the same in each */
        owned_array<template_argument> one;
        owned_array<bool> one_set;
        for (uint32_t k = 0; k < values.size(); k++) {
            /* (what another parameter deduced for the pack is not this
               element's: compared as a whole below) */
            if (k == fpack)
                one.append(template_argument());
            else
                one.append(values[k]);
            one_set.append(set[k] && k != fpack);
        }
        if (fpack >= one.size())
            return not_supported_because(at, "temp.deduct.call",
                                         "a function parameter pack with no "
                                         "template parameter pack to deduce");
        owned_array<template_argument> before;
        owned_array<bool> before_set;
        copy_deduction(one, one_set, before, before_set);
        bool deduced_element = deduce_type(p, a, one, one_set);
        int base = -1;
        if (!deduced_element) {
            if (deduction_unknowns != unknowns)
                return not_supported_because(
                    at, "temp.deduct.type",
                    "a pack element argument whose deduction is unknown");
            /* [temp.deduct.call]/4.3: a base of the argument's class */
            copy_deduction(before, before_set, one, one_set);
            base = deduce_from_base(p, a, one, one_set);
        }
        if (!deduced_element && base <= 0) {
            /* (a specialization of the parameter's own template that did
               not match may be a pattern deduce_type lacks, X<T, T...>) */
            const struct type &pattern_type = type_table[p.unqualified()];
            const struct type &element_type = type_table[a.unqualified()];
            bool same_template = pattern_type.kind == type::Kind::dependent &&
                                 pattern_type.entity &&
                                 element_type.kind == type::Kind::class_type &&
                                 element_type.entity &&
                                 specialized_template(pattern_type.entity) &&
                                 specialized_template(pattern_type.entity) ==
                                     specialized_template(element_type.entity);
            if (!failed || ((base < 0 || same_template) &&
                            deduction_may_succeed(type_table, p, a)))
                return not_supported_because(
                    at, "temp.deduct.call",
                    "a pack element argument that does not deduce");
            failed.value() = true;
            return analysis_result::well_formed;
        }
        if (!one_set[fpack])
            return not_supported_because(at, "temp.deduct.call",
                                         "a function parameter pack element "
                                         "that deduces no pack element");
        for (uint32_t k = 0; k < values.size(); k++)
            if (k != fpack && one_set[k] && !set[k]) {
                values[k] = one[k];
                set[k] = true;
            }
        elements.append(one[fpack]);
    }
    /* [temp.arg.explicit]/4: "A trailing template parameter pack not
       otherwise deduced will be deduced as an empty sequence of template
       arguments."  One deduced from another parameter (tuple<Ts...>&)
       as well as from a function parameter pack's elements has to be the
       same from both ([temp.deduct.type]/2) */
    if (fpack < ft.parameter_count && set[fpack] && !elements.empty()) {
        /* (an element deduced for the pack's own pattern, A&&, is a pack
           of that one) */
        owned_array<template_argument> flat;
        for (const template_argument &x : elements) {
            template_argument element = x;
            if (x.kind == template_argument::kind_t::pack && x.count == 1)
                element = pack_arguments[x.value];
            flat.append(element);
        }
        if (!(make_pack({flat.data(), flat.size()}) == values[fpack])) {
            if (!failed)
                return not_supported_because(
                    at, "temp.deduct.call",
                    "a pack deduced differently by another parameter and a "
                    "function pack");
            failed.value() = true;
            return analysis_result::well_formed;
        }
    }
    if (fpack < ft.parameter_count && !set[fpack]) {
        values[fpack] = make_pack({elements.data(), elements.size()});
        set[fpack] = true;
    }
    /* [temp.deduct]/5: "If a template argument has not been deduced and
       its corresponding template parameter has a default argument, the
       template argument is determined by substituting the template
       arguments determined for preceding template parameters into the
       default argument"; /1's "all of the template arguments shall have
       values" otherwise */
    if (failed) {
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            if (set[i])
                continue;
            SyntaxRef node = template_parameter_nodes[ft.first_parameter + i];
            template_parameter_parts form;
            if (!template_parameter_form(node, form) ||
                !(form.has_default || form.pack)) {
                failed.value() = true;
                return analysis_result::well_formed;
            }
        }
    }
    VTRY(r, default_template_arguments(at, function_template, values, set));
    /* [temp.deduct]/5: "If the function template has associated
       constraints ([temp.constr.decl]), those constraints are checked for
       satisfaction ([temp.constr.constr]).  If the constraints are not
       satisfied, type deduction fails." */
    bool satisfied = true;
    VTRY_SET(r, template_constraints_satisfied(function_template, values,
                                               satisfied));
    if (satisfied && first_deducible)
        VTRY_SET(r, template_template_constraints_satisfied(
                        function_template, values, first_deducible, satisfied));
    if (!satisfied) {
        if (!failed)
            return not_supported_because(at, "temp.deduct",
                                         "deduced template arguments that do "
                                         "not satisfy the constraints");
        deduction_constraint_failures++;
        failed.value() = true;
        return analysis_result::well_formed;
    }
    /* [temp.deduct.call]/4 (CWG1391): a parameter whose type has no
       template parameter is not part of the deduction, its argument
       converted as in any call; [impl.clang] one that cannot be converted
       fails the deduction before the declaration is substituted
       (googlemock's ElementsAreArray(const T *, size_t), whose
       trailing-return-type calls ElementsAreArray(pointer, pointer +
       count): itself, with a pointer for its size_t) */
    if (failed)
        for (uint32_t i = 0; i < count && i < parameter_count; i++) {
            qualified_type p = parameters[i];
            /* (between scalar types alone: the conversions of classes,
               through constructor and conversion templates, are left to
               the call) */
            if (depends_on_template_parameter(p) ||
                !scalar_type(p.unqualified()) ||
                !scalar_type(arguments[i].type.unqualified()))
                continue;
            conversion_sequence s =
                implicit_conversion_sequence(arguments[i], p, false);
            if (s.kind == conversion_sequence::form::bad) {
                deduction_argument_failures++;
                failed.value() = true;
                return analysis_result::well_formed;
            }
        }
    deduced.clear();
    for (const template_argument &x : values)
        deduced.append(x);
    return analysis_result::well_formed;
}

/*
 * [temp.deduct.funcaddr]/1: "Template arguments can be deduced from the type
 * specified when taking the address of an overloaded function.  The function
 * template's function type and the specified type are used as the types of P
 * and A, and the deduction is done as described in [temp.deduct.type]";
 * failed (when given) is set when deduction fails, as for a call's.
 */
analysis_result semantic_analysis::deduce_from_function_type(
    SyntaxRef at, template_ref function_template, qualified_type target,
    owned_array<template_argument> &deduced, bool &failed,
    optional<const owned_array<template_argument> &> explicit_arguments,
    optional<bool &> placeholder_return)
{
    failed = false;
    const struct function_template &ft = function_templates[function_template];
    /* [temp.deduct.funcaddr]/2 (via [temp.deduct.type]/5.1): a placeholder
       return type is a non-deduced context; the caller, given
       placeholder_return, finds the return type by instantiating the
       specialization, so the target's return type is compared here only
       where it is not the placeholder's (placeholder_part_of) */
    if (placeholder_return) {
        placeholder_return.value() = false;
        const struct type pf =
            type_table[entity_table[ft.entity].type.unqualified()];
        if (pf.kind == type::Kind::function &&
            contains_placeholder(pf.operand) &&
            type_table[target.unqualified()].kind == type::Kind::function) {
            const struct type tf = type_table[target.unqualified()];
            owned_array<qualified_type> parameters;
            for (uint32_t i = 0; i < tf.parameter_count; i++)
                parameters.append(
                    type_table.parameters(target.unqualified())[i]);
            target = qualified_type::make(
                type_table.function(placeholder_part_of(pf.operand, tf.operand),
                                    {parameters.data(), parameters.size()},
                                    tf.variadic, tf.non_throwing,
                                    tf.function_cv, tf.function_ref),
                target.cv());
            placeholder_return.value() = true;
        }
    }
    owned_array<template_argument> values;
    owned_array<bool> set;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        values.append(template_argument());
        set.append(false);
    }
    /* [temp.deduct]/2: the explicit template arguments first */
    /* (a trailing parameter pack: the arguments from its position on are
       its elements, [temp.variadic]/4) */
    uint32_t trailing = ft.parameter_count;
    if (ft.parameter_count &&
        template_parameter_is_pack(ft.first_parameter + ft.parameter_count - 1))
        trailing = ft.parameter_count - 1;
    size_t written = 0;
    if (explicit_arguments)
        written = explicit_arguments.value().size();
    if (written > ft.parameter_count && trailing == ft.parameter_count)
        return not_supported_because(
            at, "temp.arg.explicit",
            "more explicit template arguments than template parameters");
    for (size_t i = 0; i < written; i++)
        if (explicit_arguments.value()[i].kind ==
            template_argument::kind_t::pack)
            return not_supported_because(at, "temp.deduct.funcaddr",
                                         "an explicit pack argument when "
                                         "deducing from a function type");
    for (size_t i = 0; i < written && i < trailing; i++) {
        values[i] = explicit_arguments.value()[i];
        set[i] = true;
    }
    if (written > trailing) {
        values[trailing] =
            make_pack({&explicit_arguments.value()[trailing],
                       static_cast<uint32_t>(written - trailing)});
        set[trailing] = true;
    }
    uint32_t unknowns = deduction_unknowns;
    bool all_explicit = explicit_arguments && written >= ft.parameter_count;
    if (all_explicit) {
        /* nothing left to deduce: the caller compares the
           specialization's type with the target's */
    } else if (!deduce_type(entity_table[ft.entity].type, target, values,
                            set)) {
        if (deduction_unknowns != unknowns)
            return not_supported_because(
                at, "temp.deduct.type",
                "a target function type whose deduction is unknown");
        /* (P with the explicit arguments substituted, which reference
           collapsing ([dcl.ref]/6) may change, is not formed here) */
        if (explicit_arguments && !explicit_arguments.value().empty())
            return not_supported_because(
                at, "temp.deduct.funcaddr",
                "a target type not matching with explicit template arguments");
        failed = true;
        return analysis_result::well_formed;
    }
    /* [temp.arg.explicit]/4: a trailing pack not otherwise deduced is
       empty, where the others were written */
    if (trailing < ft.parameter_count && !set[trailing] &&
        written == trailing) {
        values[trailing] = make_pack({});
        set[trailing] = true;
    }
    /* [temp.deduct.type]/2: a non-pack parameter neither explicitly specified
       nor deduced nor defaulted fails deduction (before checking undeduced
       packs, so an overload with more parameters is eliminated cleanly). */
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        template_parameter_parts form;
        if (!set[i] && !template_parameter_is_pack(ft.first_parameter + i) &&
            template_parameter_form(
                template_parameter_nodes[ft.first_parameter + i], form) &&
            !form.has_default) {
            failed = true;
            return analysis_result::well_formed;
        }
    }
    for (uint32_t i = 0; i < ft.parameter_count; i++)
        if (template_parameter_is_pack(ft.first_parameter + i) && !set[i])
            return not_supported_because(
                at, "temp.deduct.funcaddr",
                "a pack not deduced from a function type");
    /* [temp.deduct.type]/2: a parameter neither deduced nor defaulted
       fails the deduction (reached with the return type not compared) */
    if (placeholder_return && placeholder_return.value())
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            template_parameter_parts form;
            if (!set[i] &&
                !template_parameter_is_pack(ft.first_parameter + i) &&
                template_parameter_form(
                    template_parameter_nodes[ft.first_parameter + i], form) &&
                !form.has_default) {
                failed = true;
                return analysis_result::well_formed;
            }
        }
    VTRY(r, default_template_arguments(at, function_template, values, set));
    bool satisfied = true;
    VTRY_SET(r, template_constraints_satisfied(function_template, values,
                                               satisfied));
    if (!satisfied) {
        failed = true;
        return analysis_result::well_formed;
    }
    deduced.clear();
    for (const template_argument &x : values)
        deduced.append(x);
    return analysis_result::well_formed;
}

/*
 * [temp.arg.explicit]/4: the arguments of a template-id naming a function
 * with no call and no target type: those written, then the default
 * template-arguments ([temp.deduct]/5); nothing is left to deduce them
 * from, so one without either, or a pack written, is not analysed.
 */
analysis_result semantic_analysis::arguments_without_deduction(
    SyntaxRef at, template_ref function_template,
    owned_array<template_argument> &arguments, bool &failed)
{
    const struct function_template ft = function_templates[function_template];
    auto written = static_cast<uint32_t>(arguments.size());
    owned_array<template_argument> values;
    owned_array<bool> set;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        uint32_t p = ft.first_parameter + i;
        template_argument v;
        if (i < written) {
            if (template_parameter_is_pack(p)) {
                /* [temp.arg.explicit]/9: the arguments from here on are the
                   pack's */
                owned_array<template_argument> rest;
                for (uint32_t k = i; k < written; k++)
                    rest.append(arguments[k]);
                v = make_pack({rest.data(), rest.size()});
            } else {
                v = arguments[i];
            }
        } else {
            template_parameter_parts form;
            if (!template_parameter_form(template_parameter_nodes[p], form) ||
                !(form.has_default || form.pack))
                return not_supported_because(
                    at, "over.over",
                    "a template-id with not all template arguments in a value "
                    "use");
            /* [temp.arg.explicit]/4: a pack with no argument is empty */
            if (form.pack && !form.has_default)
                v = make_pack({});
        }
        values.append(v);
        set.append(i < written);
    }
    VTRY(r, default_template_arguments(at, function_template, values, set));
    bool satisfied = true;
    VTRY_SET(r, template_constraints_satisfied(function_template, values,
                                               satisfied));
    if (!satisfied) {
        failed = true;
        return analysis_result::well_formed;
    }
    arguments.clear();
    for (const template_argument &x : values)
        arguments.append(x);
    return analysis_result::well_formed;
}

/*
 * [temp.deduct.call]/6: "When P is a function type, function pointer type, or
 * pointer-to-member-function type: If the argument is an overload set
 * containing one or more function templates, the parameter is treated as a
 * non-deduced context.  If the argument is an overload set (not containing
 * function templates), trial argument deduction is attempted using each of
 * the members of the set.  If deduction succeeds for only one of the
 * overload set members, that member is used as the argument value for the
 * deduction.  If deduction succeeds for more than one member of the overload
 * set the parameter is treated as a non-deduced context."  For a P of
 * another form, no function type is deduced from the set: deduction fails.
 */
analysis_result semantic_analysis::deduce_from_overload_set(
    SyntaxRef at, qualified_type p, const expression_meaning &argument,
    owned_array<template_argument> &values, owned_array<bool> &set,
    optional<bool &> failed)
{
    qualified_type ft;
    entity_index member_class = 0;
    qualified_type referred = p;
    const struct type &pr = type_table[p.unqualified()];
    if (pr.kind == type::Kind::lvalue_reference ||
        pr.kind == type::Kind::rvalue_reference)
        referred = pr.operand;
    /* [temp.deduct.call]/6 applies to a P of function, function pointer or
       pointer-to-member-function type; an overload set for a P that is a
       template parameter alone deduces nothing (a non-deduced context, as
       clang: its default argument may give it, ExprMutationAnalyzer's
       tryEachMatch<T, F = ...>) */
    if (type_table[referred.unqualified()].kind ==
        type::Kind::template_parameter)
        return analysis_result::well_formed;
    if (!function_target(referred, ft, member_class)) {
        if (!failed)
            return not_supported_because(
                at, "temp.deduct.call",
                "an overload set argument for a parameter of no function type");
        failed.value() = true;
        return analysis_result::well_formed;
    }
    function_set members;
    if (!function_set_at(argument.overload_name, members))
        return not_supported_because(
            at, "temp.deduct.call",
            "an overload set argument whose functions cannot be listed");
    if (!members.templates.empty())
        return analysis_result::well_formed;
    /* a pointer to member of a class that depends on a template
       parameter (T::*) has no class entity yet */
    bool member = member_class || type_table[referred.unqualified()].kind ==
                                      type::Kind::pointer_to_member;
    /* [expr.unary.op]/4: only a qualified name forms a pointer to member */
    if (!is_scope_operator_before(argument.overload_name)) {
        member_class = 0;
        member = false;
    }
    owned_array<template_argument> success;
    owned_array<bool> success_set;
    uint32_t count = 0;
    /* [over.over]/3 (a pointer to member function): the member's
       cv-qualifier-seq is kept in the entity, so the target is compared
       without the one it has */
    qualified_type compared = ft;
    Qualifiers wanted_cv = cv_none;
    if (member) {
        const struct type &tf = type_table[ft.unqualified()];
        if (tf.function_ref != RefQualifier::none)
            return not_supported_because(
                at, "temp.deduct.call",
                "an overload set argument for a ref-qualified member function "
                "pointer");
        wanted_cv = tf.function_cv;
        compared = qualified_type::make(
            type_table.function_qualified(ft.unqualified(), cv_none,
                                          RefQualifier::none),
            ft.cv());
    }
    for (entity_index f : members.functions) {
        if (entity_table[f].nonstatic_member != member)
            continue;
        if (member &&
            (entity_table[f].member_cv & (cv_const | cv_volatile)) != wanted_cv)
            continue;
        owned_array<template_argument> trial;
        owned_array<bool> trial_set;
        copy_deduction(values, set, trial, trial_set);
        uint32_t unknowns = deduction_unknowns;
        /* a pointer to member deduces its class too (children_t T::* from
           &While::children: T is While, [expr.unary.op]/3) */
        qualified_type parameter_type = compared;
        qualified_type argument_type = entity_table[f].type;
        if (member &&
            type_table[referred.unqualified()].kind ==
                type::Kind::pointer_to_member &&
            entity_table[entity_table[f].enclosing].kind ==
                entity::Kind::class_type) {
            parameter_type =
                qualified_type::make(referred.unqualified(), cv_none);
            qualified_type pointee = entity_table[f].type;
            if (entity_table[f].member_cv ||
                entity_table[f].member_ref != RefQualifier::none)
                pointee = qualified_type::make(
                    type_table.function_qualified(pointee.unqualified(),
                                                  entity_table[f].member_cv,
                                                  entity_table[f].member_ref),
                    cv_none);
            argument_type =
                qualified_type::make(type_table.pointer_to_member(
                                         entity_table[f].enclosing, pointee),
                                     cv_none);
        }
        if (!deduce_type(parameter_type, argument_type, trial, trial_set)) {
            if (deduction_unknowns != unknowns)
                return not_supported_because(
                    at, "temp.deduct.type",
                    "an overload set member whose deduction is unknown");
            continue;
        }
        count++;
        copy_deduction(trial, trial_set, success, success_set);
    }
    if (count == 0) {
        if (!failed)
            return not_supported_because(
                at, "temp.deduct.call",
                "an overload set argument with no member that deduces");
        failed.value() = true;
        return analysis_result::well_formed;
    }
    if (count == 1)
        copy_deduction(success, success_set, values, set);
    return analysis_result::well_formed;
}

} // namespace cplusplus
