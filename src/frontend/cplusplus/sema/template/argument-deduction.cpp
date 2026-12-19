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

/* whether deducing p deduces a noexcept-specifier: a pointer to a function
   noexcept(B), B a template parameter ([temp.deduct.type]/8) */
/* whether p's noexcept is a template parameter still to be deduced, not
   one the explicit_count explicit arguments give */
bool SemanticAnalysis::deduces_noexcept(QualifiedType p,
                                        size_t explicit_count) const
{
    const Optional<sema::PointerType> pointer = as_pointer_type(p);
    if (!pointer)
        return false;
    const struct Type &f = type_table[pointer->pointee().unqualified()];
    return f.kind == Type::Kind::Function && f.dependent_noexcept && f.entity &&
           static_cast<size_t>(entity_table[f.entity].value) >= explicit_count;
}

/* a pointer to a noexcept function as the pointer to the same function
   type without it ([conv.fctptr]/1); none (bits 0) for any other type */
QualifiedType SemanticAnalysis::throwing_function_pointer(QualifiedType a)
{
    /* (a pointer to member function the same, [conv.fctptr]/1) */
    const struct Type &named = type_table[a.unqualified()];
    if (named.kind == Type::Kind::PointerToMember && !named.bound) {
        const QualifiedType g = with_non_throwing(named.operand, false);
        if (g == named.operand)
            return {};
        return QualifiedType::make(
            type_table.pointer_to_member(named.entity, g), a.cv());
    }
    const Optional<sema::PointerType> pointer = as_pointer_type(a);
    if (!pointer)
        return {};
    const QualifiedType f = with_non_throwing(pointer->pointee(), false);
    if (f == pointer->pointee())
        return {};
    return QualifiedType::make(type_table.pointer_to(f), a.cv());
}

/* the function type t, with or without noexcept (another type as it is) */
QualifiedType SemanticAnalysis::with_non_throwing(QualifiedType t,
                                                  bool non_throwing)
{
    const struct Type f = type_table[t.unqualified()];
    if (f.kind != Type::Kind::Function || f.non_throwing == non_throwing)
        return t;
    OwnedArray<QualifiedType> copied;
    for (QualifiedType parameter : type_table.parameters(t.unqualified()))
        copied.append(parameter);
    return QualifiedType::make(
        type_table.function(f.operand, {copied.data(), copied.size()},
                            f.variadic, non_throwing, f.function_cv,
                            f.function_ref),
        t.cv());
}

QualifiedType SemanticAnalysis::remove_cv(QualifiedType t, Qualifiers cv)
{
    const struct Type record = type_table[t.unqualified()];
    if (record.kind != Type::Kind::Array)
        return QualifiedType::make(t.unqualified(), t.cv().without(cv));
    QualifiedType element = remove_cv(record.operand, cv);
    /* (a variable bound, GNU's VLA, keeps the expression it is) */
    if (record.variable_bound)
        return QualifiedType::make(
            type_table.array_of_variable_bound(element, record.variable_bound),
            t.cv().without(cv));
    if (record.entity)
        return QualifiedType::make(type_table.array_of_parameter_bound(
                                       element, record.entity, record.bound),
                                   t.cv().without(cv));
    if (record.bound_known)
        return QualifiedType::make(type_table.array_of(element, record.bound),
                                   t.cv().without(cv));
    return QualifiedType::make(type_table.array_of_unknown_bound_of(element),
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
/* [dcl.type.auto.deduct]: a non-type parameter declared auto, or a pointer
   to that (auto **), takes a value of type y */
bool SemanticAnalysis::deduces_placeholder_pointer(QualifiedType x,
                                                   QualifiedType y) const
{
    while (type_table[x.unqualified()].kind == Type::Kind::Pointer &&
           type_table[y.unqualified()].kind == Type::Kind::Pointer) {
        x = type_table[x.unqualified()].operand;
        y = type_table[y.unqualified()].operand;
    }
    return type_table[x.unqualified()].kind == Type::Kind::Placeholder;
}

bool SemanticAnalysis::deduce_type(QualifiedType p, QualifiedType a,
                                   OwnedArray<TemplateArgument> &deduced,
                                   OwnedArray<bool> &set, bool exact)
{
    /* [ext:clang_vla] a variable length array type is deduced from no
       template argument (clang: "no matching function"); a placeholder's
       type is (auto p = (int (*)[n])q) */
    if (has_variable_bound(a) && !placeholder_deduction)
        return false;
    const struct Type &pr = type_table[p.unqualified()];
    if (pr.kind == Type::Kind::TemplateParameter) {
        /* (P's cv-qualifiers beyond A's: [temp.deduct.call]/4.1's "more
           cv-qualified" deduced A, or 4.2's qualification conversion; the
           call's conversions check the rest.  An array's cv-qualifiers are
           its elements', [basic.type.qualifier]/3) */
        Qualifiers acv = cv_of(type_table, a);
        if (exact && p.cv().without(acv))
            return false;
        auto i = static_cast<uint32_t>(entity_table[pr.entity].value);
        QualifiedType value = remove_cv(a, p.cv());
        if (entity_table[pr.entity].value >= deduced.size())
            return false;
        if (set[i] && !(deduced[i].type == value))
            return false;
        deduced[i].type = value;
        set[i] = true;
        return true;
    }
    /* [temp.arg.nontype]/1, [dcl.type.auto.deduct]/4: a placeholder in a
       non-type parameter's type (auto (*P)(T, U)'s return type) is deduced
       from the argument's own; the types around it are compared, and
       placeholder_type_deduces orders two of them */
    if (pr.kind == Type::Kind::Placeholder && matching_partial)
        return true;
    /* [temp.deduct.decl]/1 with [temp.over.link]/7: a declared return type
       of a constrained placeholder, whose type-constraint is written anew:
       the same concept of the same placeholder (its arguments name
       parameters the rest of the type deduces) */
    if (matching_declaration && same_constrained_placeholder(p, a))
        return true;
    /* [temp.deduct.decl]/1: a declaration's noexcept-specifier is not
       compared, so a function type that names no template parameter is
       compared part by part (an explicit instantiation of a template
       declared noexcept leaves it out: libstdc++'s has_facet) */
    bool function_declaration =
        matching_declaration && pr.kind == Type::Kind::Function &&
        type_table[a.unqualified()].kind == Type::Kind::Function;
    if (!depends_on_template_parameter(p) &&
        !(matching_partial && contains_placeholder(p)) && !function_declaration)
        return p == a;
    if (pr.kind == Type::Kind::Dependent &&
        entity_table[pr.entity].kind == Entity::Kind::DependentMember) {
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
        const struct Type &ar = type_table[a.unqualified()];
        if (ar.kind != Type::Kind::Dependent || p.cv() != a.cv() ||
            entity_table[ar.entity].kind != Entity::Kind::DependentMember ||
            entity_table[ar.entity].name != entity_table[pr.entity].name)
            return false;
        return deduce_type(
            QualifiedType::make(type_index_in(entity_table[pr.entity].value),
                                cv_none),
            QualifiedType::make(type_index_in(entity_table[ar.entity].value),
                                cv_none),
            deduced, set, exact);
    }
    if (pr.kind == Type::Kind::Dependent && exact &&
        entity_table[pr.entity].kind == Entity::Kind::DependentWritten) {
        /* [temp.over.link]/5: two declarations' decltype(e) are equivalent
           when their operands are written with the same tokens and name
           the same things, the template parameters renamed: the types
           their names are bound to compared as any two are */
        const struct Type &ar = type_table[a.unqualified()];
        if (ar.kind == Type::Kind::Dependent &&
            entity_table[ar.entity].kind == Entity::Kind::DependentWritten &&
            p.cv() == a.cv() && p.unqualified() != a.unqualified() &&
            !matching_partial && !matching_substituted &&
            written_types_correspond(declared_of(pr.entity),
                                     declared_of(ar.entity), deduced, set))
            return true;
    }
    if (pr.kind == Type::Kind::Dependent && exact &&
        entity_table[pr.entity].kind == Entity::Kind::TypeTransformation) {
        /* [temp.over.link]/6: two declarations' __add_pointer(T) are
           equivalent when their operands are, the template parameters
           renamed: the operands compared as the dependent member's
           qualifiers are */
        const struct Type &ar = type_table[a.unqualified()];
        if (ar.kind == Type::Kind::Dependent &&
            entity_table[ar.entity].kind == Entity::Kind::TypeTransformation &&
            entity_table[ar.entity].name == entity_table[pr.entity].name &&
            p.cv() == a.cv() &&
            (entity_table[ar.entity].value >> 32) ==
                (entity_table[pr.entity].value >> 32))
            return deduce_type(
                QualifiedType::make(type_index_in(static_cast<uint32_t>(
                                        entity_table[pr.entity].value)),
                                    cv_none),
                QualifiedType::make(type_index_in(static_cast<uint32_t>(
                                        entity_table[ar.entity].value)),
                                    cv_none),
                deduced, set, exact);
    }
    if (pr.kind == Type::Kind::Dependent && !exact) {
        /* [temp.alias]/2: an alias template-id is equivalent to the
           associated type: one whose type names no template parameter
           (template<class K> using key_arg = key_type) deduces nothing
           and leaves the argument to the conversions; its template
           arguments are substituted with the parameter's type
           ([temp.alias]/4) */
        QualifiedType expansion =
            entity_table[pr.entity].details().alias_expansion;
        if (expansion.unqualified() &&
            !depends_on_template_parameter(expansion))
            return true;
    }
    if (pr.kind == Type::Kind::Dependent &&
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
    if (pr.kind == Type::Kind::Dependent) {
        /* [temp.alias]/2: an alias template-id not formed yet (a pack
           expansion among its arguments) is the associated type; one
           written as a typename-specifier names a member by a
           qualified-id, a non-deduced context
           ([temp.deduct.type]/5.1) */
        if (TemplateRef alias = template_record(template_name_or_none(
                index_of(specialized_template(pr.entity))))) {
            const FunctionTemplate &f = function_templates[alias];
            if (f.is_alias && f.definition) {
                for (TokenIndex t = f.definition.first_token();
                     t < f.definition.end_token(); t++)
                    if (SyntaxElement::from_token(t).is(
                            StandardKeyword::Typename))
                        return true;
            }
        }
        /* [temp.deduct.type]/8's TT<T>: a class template's specialization,
           whose arguments are deduced from those of A's, a
           specialization of the same template */
        const struct Type &ar = type_table[a.unqualified()];
        /* comparing two declarations ([temp.over.link]/7), A a
           specialization in the other's template parameters */
        bool dependent = exact && ar.kind == Type::Kind::Dependent &&
                         entity_table[ar.entity].instantiation;
        /* ([temp.deduct.call]/4.1: P may be more cv-qualified) */
        if ((ar.kind != Type::Kind::ClassType && !dependent) ||
            (a.cv().without(p.cv())) || (exact && p.cv() != a.cv()) ||
            (!dependent && !entity_table[ar.entity].instantiation))
            return false;
        Optional<sema::Declared> pt = specialized_template(pr.entity);
        Optional<sema::Declared> at = specialized_template(ar.entity);
        bool ttp_trailing_pack = false;
        uint32_t ttp_fixed = 0;
        uint32_t ttp_defaulted = 0;
        if (template_template_parameter(pt.value())) {
            /* /8's TT<T> or TT<T, Rest...>: TT a template template-parameter,
               deduced as A's template when their parameters match
               ([temp.arg.template]/3) */
            const FunctionTemplate x =
                function_templates[entity_table[pt].template_record];
            const FunctionTemplate y =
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
                /* (the trailing pack's parameters of A's template are of the
                   kind of TT's pack: types, or values (template<auto...>
                   against template<int...>, boost.mp11's value lists)) */
                const Entity::Kind pack_kind =
                    entity_table[template_parameter_entities[x.first_parameter +
                                                             fixed]]
                        .kind;
                for (uint32_t j = fixed; j < y.parameter_count; j++) {
                    Optional<sema::Declared> pe =
                        template_parameter_entities[y.first_parameter + j];
                    if (entity_table[pe].kind != pack_kind)
                        return false;
                }
                ttp_trailing_pack = true;
                ttp_fixed = fixed;
            } else {
                for (uint32_t i = 0;
                     i < specialization_argument_count(declared_of(pr.entity));
                     i++)
                    if (specialization_template_argument(declared_of(pr.entity),
                                                         i)
                            .kind == TemplateArgument::KindT::Pack) {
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
                    DefaultsMatch dm = DefaultsMatch::Yes;
                    if (!dependent)
                        dm = trailing_arguments_are_defaults(class_of(a),
                                                             x.parameter_count);
                    switch (dm) {
                    case DefaultsMatch::Yes:
                        break;
                    case DefaultsMatch::No:
                        return false;
                    case DefaultsMatch::Unknown:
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
            TemplateArgument named;
            named.kind = TemplateArgument::KindT::TemplateName;
            named.value = index_of(at).index();
            if (set[k] && !(deduced[k] == named))
                return false;
            deduced[k] = named;
            set[k] = true;
        } else if (at != pt) {
            return false;
        }

        uint32_t count = specialization_argument_count(declared_of(pr.entity));
        uint32_t ar_count =
            specialization_argument_count(declared_of(ar.entity));
        if (ttp_trailing_pack && count == ttp_fixed + 1 &&
            specialization_template_argument(declared_of(pr.entity), ttp_fixed)
                    .kind == TemplateArgument::KindT::Pack) {
            if (ar_count < ttp_fixed)
                return false;
            for (uint32_t i = 0; i < ttp_fixed; i++) {
                const TemplateArgument &x =
                    specialization_template_argument(declared_of(pr.entity), i);
                const TemplateArgument &y =
                    specialization_template_argument(declared_of(ar.entity), i);
                if (x.kind == TemplateArgument::KindT::Type) {
                    if (!deduce_type(x.type, y.type, deduced, set, exact))
                        return false;
                } else if (!(x == y)) {
                    return false;
                }
            }
            OwnedArray<TemplateArgument> flat;
            for (uint32_t i = ttp_fixed; i < ar_count; i++) {
                const TemplateArgument &y =
                    specialization_template_argument(declared_of(ar.entity), i);
                if (y.kind == TemplateArgument::KindT::Pack) {
                    for (const auto &argument :
                         pack_arguments.run(y.value, y.count))
                        flat.append(argument);
                } else {
                    flat.append(y);
                }
            }
            TemplateArgument y_pack = make_pack({flat.data(), flat.size()});
            const TemplateArgument x_pack = specialization_template_argument(
                declared_of(pr.entity), ttp_fixed);
            return deduce_pack_argument(x_pack, y_pack, deduced, set);
        }
        /* [temp.deduct.type]/9: a trailing pack expansion in the pattern
           covering non-pack parameters (and possibly a trailing pack) of the
           template, e.g. Typedef<TBase, TProps...> against
           Typedef<int, Tag, Prop1, Prop2> */
        if (!dependent && count > 0 && count <= ar_count &&
            specialization_template_argument(declared_of(pr.entity), count - 1)
                    .kind == TemplateArgument::KindT::Pack &&
            (count < ar_count ||
             specialization_template_argument(declared_of(ar.entity), count - 1)
                     .kind != TemplateArgument::KindT::Pack)) {
            uint32_t fixed = count - 1;
            for (uint32_t i = 0; i < fixed; i++) {
                const TemplateArgument &x =
                    specialization_template_argument(declared_of(pr.entity), i);
                const TemplateArgument &y =
                    specialization_template_argument(declared_of(ar.entity), i);
                if (x.kind == TemplateArgument::KindT::Type) {
                    if (!deduce_type(x.type, y.type, deduced, set, exact))
                        return false;
                } else if (!deduce_argument(x, y, deduced, set)) {
                    return false;
                }
            }
            OwnedArray<TemplateArgument> flat;
            for (uint32_t i = fixed; i < ar_count; i++) {
                const TemplateArgument &y =
                    specialization_template_argument(declared_of(ar.entity), i);
                if (y.kind == TemplateArgument::KindT::Pack) {
                    for (const auto &argument :
                         pack_arguments.run(y.value, y.count))
                        flat.append(argument);
                } else {
                    flat.append(y);
                }
            }
            TemplateArgument y_pack = make_pack({flat.data(), flat.size()});
            const TemplateArgument x_pack =
                specialization_template_argument(declared_of(pr.entity), fixed);
            return deduce_pack_argument(x_pack, y_pack, deduced, set);
        }
        if (count != ar_count && !(ttp_defaulted && count == ttp_defaulted))
            return false;
        for (uint32_t i = 0; i < count; i++) {
            const TemplateArgument &x =
                specialization_template_argument(declared_of(pr.entity), i);
            const TemplateArgument &y =
                specialization_template_argument(declared_of(ar.entity), i);
            if (x.kind == TemplateArgument::KindT::Type) {
                /* [temp.deduct.type]/5.1: an argument that is a dependent
                   member (ConstOrV<U, typename traits<U>::constexpr_type>)
                   is a non-deduced context: it is checked against the
                   concrete argument once U is deduced from the others */
                const struct Type &xr = type_table[x.type.unqualified()];
                if (!matching_declaration && xr.kind == Type::Kind::Dependent &&
                    entity_table[xr.entity].kind ==
                        Entity::Kind::DependentMember &&
                    !depends_on_template_parameter(y.type))
                    continue;
                if (!deduce_type(x.type, y.type, deduced, set, exact))
                    return false;
                continue;
            }
            /* /9: a pack's elements in turn, the pattern's own pack
               (Ts...) the rest */
            if (x.kind == TemplateArgument::KindT::Pack) {
                if (y.kind != TemplateArgument::KindT::Pack)
                    return false;
                /* partial ordering deduces from a dependent A as from any
                   other ([temp.deduct.partial]/8) */
                if (dependent && !ordering && matching_partial &&
                    declaring_member_head) {
                    /* a member defined outside its partial specialization
                       (template <class... B> int lit<bytes<B...>>::d): the
                       pack B is deduced as itself */
                    if (!deduce_pack_argument(x, y, deduced, set))
                        return false;
                    continue;
                }
                if (dependent && !ordering) {
                    /* the two declarations' pack expansions of the
                       parameter at the same position (Ts... and Us...) */
                    if (x.count != y.count)
                        return false;
                    for (uint32_t k = 0; k < x.count; k++) {
                        const TemplateArgument &e = pack_arguments[x.value + k];
                        const TemplateArgument &f = pack_arguments[y.value + k];
                        if (e.kind != f.kind)
                            return false;
                        if (e.kind == TemplateArgument::KindT::Pack) {
                            if (e.count != f.count || e.value != f.value)
                                return false;
                            continue;
                        }
                        /* (a non-type element, a template parameter's
                           name among them: IS<k> for int... of IS, V8's
                           Module::InState<SourceTextModule, kFromState>) */
                        if (e.kind == TemplateArgument::KindT::Value) {
                            if (!deduce_argument(e, f, deduced, set))
                                return false;
                            continue;
                        }
                        if (e.kind != TemplateArgument::KindT::Type ||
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
                Entity::Kind::DependentValue) {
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
                    y.kind == TemplateArgument::KindT::Value &&
                    y.template_entity &&
                    entity_table[y.template_entity].kind ==
                        Entity::Kind::DependentValue &&
                    distinct_dependent_structures(
                        declared_of(index_of(x.template_entity)),
                        declared_of(index_of(y.template_entity))))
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
            if (x.kind == TemplateArgument::KindT::Value &&
                x.type.unqualified() && y.type.unqualified()) {
                if (depends_on_template_parameter(x.type)) {
                    if (!deduce_type(x.type, y.type, deduced, set, exact))
                        return false;
                } else if (!deduces_placeholder_pointer(x.type, y.type) &&
                           !(x.type.unqualified() == y.type.unqualified())) {
                    /* [impl.clang]: matching a partial specialization, an
                       integral value converts to its parameter's integral
                       type as a converted constant expression would
                       ([expr.const]/10: no narrowing); template<int N>
                       struct L<N> matches
                       L<3L> but not L<(1L << 40)> */
                    uint64_t converted = 0;
                    if (matching_partial &&
                        y.kind == TemplateArgument::KindT::Value &&
                        !y.template_entity &&
                        integral_value_converts(y.value, y.type, x.type,
                                                converted)) {
                        TemplateArgument c = y;
                        c.type =
                            QualifiedType::make(x.type.unqualified(), cv_none);
                        c.value = converted;
                        if (set[k] && !(deduced[k] == c))
                            return false;
                        deduced[k] = c;
                        set[k] = true;
                        continue;
                    }
                    deduction_value_type_mismatches++;
                    return false;
                }
            }
            /* [temp.deduct.type]/13 with [dcl.type.auto.deduct]: auto
               deduces no reference, which decltype(auto) alone does */
            if (y.kind == TemplateArgument::KindT::Value && y.type.bits &&
                (type_table[y.type.unqualified()].kind ==
                     Type::Kind::LvalueReference ||
                 type_table[y.type.unqualified()].kind ==
                     Type::Kind::RvalueReference) &&
                x.template_entity) {
                bool decltype_auto = false;
                uint32_t named_concept = 0;
                QualifiedType declared = entity_table[x.template_entity].type;
                if (contains_placeholder(declared, decltype_auto,
                                         named_concept) &&
                    !decltype_auto)
                    return false;
            }
            /* (an explicitly specified unscoped enumerator for a parameter
               of the enumeration that names an integral parameter of the
               template: substituted first, it is the promoted value
               ([temp.deduct]/2, [conv.prom]/4): LLVM's PointerSumType
               LookupOverload<N>) */
            if (set[k] && deduced[k].kind == TemplateArgument::KindT::Value &&
                y.kind == TemplateArgument::KindT::Value &&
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
    const struct Type &ar = type_table[a.unqualified()];
    /* [temp.deduct.call]/4.1: a deduced A more cv-qualified than a vector
       argument, as a template parameter's above */
    bool more_qualified_vector =
        !exact &&
        (pr.kind == Type::Kind::ExtVector || pr.kind == Type::Kind::Vector) &&
        !a.cv().without(p.cv());
    /* [temp.deduct.decl]/1 with [temp.deduct.type]/4: an explicit
       specialization's declared type is the template's with the arguments
       substituted, whose reference collapsing ([dcl.ref]/6) makes T&& an
       lvalue reference for T an lvalue reference (f(int&) for f(T&&)) */
    if ((matching_declaration || matching_funcaddr) &&
        pr.kind == Type::Kind::RvalueReference &&
        ar.kind == Type::Kind::LvalueReference && !p.cv() && !a.cv() &&
        type_table[pr.operand.unqualified()].kind ==
            Type::Kind::TemplateParameter &&
        !pr.operand.cv())
        return deduce_type(pr.operand, a, deduced, set, exact);
    if (pr.kind != ar.kind || (p.cv() != a.cv() && !more_qualified_vector))
        return false;
    switch (pr.kind) {
    case Type::Kind::Pointer:
    case Type::Kind::BlockPointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::PackExpansion:
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case Type::Kind::PointerToMember: {
        /* [temp.deduct.type]/8's T C::*, "T (C::*)()": C deduced from the
           class of A's, whose type is entity's */
        if (pr.entity) {
            if (pr.entity != ar.entity || pr.bound != ar.bound)
                return false;
        } else {
            QualifiedType pc =
                QualifiedType::make(type_index_in(pr.bound), cv_none);
            QualifiedType ac =
                QualifiedType::make(type_index_in(ar.bound), cv_none);
            if (ar.entity)
                ac = QualifiedType::make(
                    entity_table[ar.entity].type.unqualified(), cv_none);
            if (!deduce_type(pc, ac, deduced, set, exact))
                return false;
        }
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    }
    case Type::Kind::Array:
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
                if (deduced[i].kind != TemplateArgument::KindT::Value ||
                    index_of(deduced[i].template_entity) != ar.entity)
                    return false;
            } else {
                deduced[i].kind = TemplateArgument::KindT::Value;
                deduced[i].template_entity = declared_or_none(ar.entity);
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
                !deduce_bound(declared_of(pr.entity), ar.bound, deduced, set))
                return false;
        } else if (pr.bound_known != ar.bound_known || pr.bound != ar.bound ||
                   ar.entity) {
            return false;
        }
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case Type::Kind::ExtVector:
        /* [ext:clang_ext_vector_type] T ext_vector_type(N): N deduced from
           A's element count, as T[N]'s bound ([temp.deduct.type]/8) */
        if (pr.entity && ar.entity) {
            /* [temp.deduct.partial]: N against the other template's own,
               not compared here */
            deduction_unknowns++;
            return false;
        }
        if (pr.entity) {
            if (!deduce_bound(declared_of(pr.entity), ar.bound, deduced, set))
                return false;
        } else if (pr.bound != ar.bound || ar.entity) {
            return false;
        }
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case Type::Kind::Matrix:
        /* [ext:clang_matrix_type] each dimension deduced as T[N]'s bound
           when it names a parameter, else the same */
        if ((pr.entity && ar.entity) ||
            (pr.second_entity && ar.second_entity)) {
            deduction_unknowns++;
            return false;
        }
        if (pr.entity) {
            if (!deduce_bound(declared_of(pr.entity), ar.bound & 0xffffffff,
                              deduced, set))
                return false;
        } else if ((pr.bound & 0xffffffff) != (ar.bound & 0xffffffff) ||
                   ar.entity) {
            return false;
        }
        if (pr.second_entity) {
            if (!deduce_bound(declared_of(pr.second_entity), ar.bound >> 32,
                              deduced, set))
                return false;
        } else if ((pr.bound >> 32) != (ar.bound >> 32) || ar.second_entity) {
            return false;
        }
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case Type::Kind::Vector:
        /* [ext:gnu_vector_size] the element deduced, the count the same */
        if (pr.bound != ar.bound)
            return false;
        return deduce_type(pr.operand, ar.operand, deduced, set, exact);
    case Type::Kind::Function: {
        /* [temp.deduct.decl]/1: the declaration's noexcept-specifier is not
           deduced from: a template's, dependent, is known after the
           arguments are substituted (std::swap<J>'s) */
        if (pr.variadic != ar.variadic || pr.function_cv != ar.function_cv ||
            pr.function_ref != ar.function_ref)
            return false;
        if (!matching_declaration && !ordering_dependent_noexcept) {
            if (pr.dependent_noexcept) {
                if (pr.entity && !ar.dependent_noexcept) {
                    if (!deduce_bound(declared_of(pr.entity), ar.non_throwing,
                                      deduced, set, FundamentalType::Bool))
                        return false;
                }
            } else if (ar.dependent_noexcept ||
                       pr.non_throwing != ar.non_throwing) {
                return false;
            }
        }
        CheckedSpan<const QualifiedType> pp =
            type_table.parameters(p.unqualified());
        CheckedSpan<const QualifiedType> ap =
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
                           Type::Kind::PackExpansion;
            bool ap_pack = type_table[ap[i].unqualified()].kind ==
                           Type::Kind::PackExpansion;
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
                Type::Kind::PackExpansion) {
                const struct Type &name =
                    type_table[type_table[pp[i].unqualified()]
                                   .operand.unqualified()];
                if (i + 1 == pr.parameter_count &&
                    name.kind == Type::Kind::Dependent) {
                    /* [temp.deduct.type]/5: a trailing function parameter pack
                       whose pattern is a non-deduced context (e.g.
                       typename ForwardT<Args>::type...) does not participate in
                       deduction; the pack is supplied explicitly or empty. */
                    non_deduced_pack = true;
                    fixed = i;
                    continue;
                }
                if (i + 1 != pr.parameter_count && matching_partial &&
                    !ordering && exact) {
                    /* [temp.deduct.type]/5.7: a function parameter pack
                       not at the end is a non-deduced context: the other
                       parameters deduce, the substituted arguments decide
                       ([temp.class.spec.match]/2).  [impl.clang] The pack
                       takes none of A's parameters here */
                    if (ar.parameter_count + 1 != pr.parameter_count)
                        return false;
                    if (!deduce_type(pr.operand, ar.operand, deduced, set,
                                     exact))
                        return false;
                    for (uint32_t j = 0; j < ar.parameter_count; j++) {
                        uint32_t mine = j;
                        if (j >= i)
                            mine = j + 1;
                        if (type_table[ap[j].unqualified()].kind ==
                                Type::Kind::PackExpansion ||
                            !deduce_type(pp[mine], ap[j], deduced, set, exact))
                            return false;
                    }
                    matched_nondeduced_pattern = true;
                    return true;
                }
                Optional<sema::Declared> pack_of = pack_pattern_parameter(
                    type_table[pp[i].unqualified()].operand);
                if (i + 1 != pr.parameter_count || !pack_of ||
                    entity_table[pack_of.value()].value >= deduced.size()) {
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
                                     Type::Kind::PackExpansion)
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
                    Type::Kind::PackExpansion ||
                !deduce_type(pp[i], ap[i], deduced, set, exact))
                return false;
        if (fixed != pr.parameter_count && !non_deduced_pack) {
            OwnedArray<TemplateArgument> rest;
            QualifiedType pattern = type_table[pp[fixed].unqualified()].operand;
            Optional<sema::Declared> pack_parameter =
                pack_pattern_parameter(pattern);
            uint64_t pack_slot = entity_table[pack_parameter.value()].value;
            bool bare = type_table[pattern.unqualified()].kind ==
                            Type::Kind::TemplateParameter &&
                        !pattern.cv();
            for (uint32_t i = fixed; i < ar.parameter_count; i++) {
                TemplateArgument element;
                const struct Type &at = type_table[ap[i].unqualified()];
                if (!bare) {
                    /* [temp.deduct.type]/10: the pattern (const P&) is
                       compared with each remaining parameter type of A,
                       each comparison deducing one element of P */
                    if (at.kind == Type::Kind::PackExpansion) {
                        deduction_unknowns++;
                        return false;
                    }
                    OwnedArray<TemplateArgument> one;
                    OwnedArray<bool> one_set;
                    for (size_t k = 0; k < deduced.size(); k++) {
                        one.append(deduced[k]);
                        one_set.append(set[k]);
                    }
                    uint64_t slot = pack_slot;
                    one_set[slot] = false;
                    one[slot] = TemplateArgument{};
                    if (!deduce_type(pattern, ap[i], one, one_set, exact) ||
                        !one_set[slot])
                        return false;
                    rest.append(one[slot]);
                    continue;
                }
                if (exact && ar.parameter_count == fixed + 1 &&
                    at.kind == Type::Kind::PackExpansion &&
                    type_table[at.operand.unqualified()].kind ==
                        Type::Kind::TemplateParameter &&
                    !at.operand.cv()) {
                    sema::Declared ae = declared_of(
                        type_table[at.operand.unqualified()].entity);
                    element.kind = TemplateArgument::KindT::Pack;
                    element.count = UINT32_MAX;
                    element.value = entity_table[ae].value;
                    element.template_entity = ae;
                } else {
                    element.type = ap[i];
                }
                rest.append(element);
            }
            TemplateArgument pack = make_pack({rest.data(), rest.size()});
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
Optional<sema::Declared>
SemanticAnalysis::pack_pattern_parameter(QualifiedType pattern) const
{
    for (;;) {
        const struct Type &t = type_table[pattern.unqualified()];
        switch (t.kind) {
        case Type::Kind::TemplateParameter:
            return declared_or_none(t.entity);
        case Type::Kind::LvalueReference:
        case Type::Kind::RvalueReference:
        case Type::Kind::Pointer:
            pattern = t.operand;
            break;
        default:
            return {};
        }
    }
}

/* [temp.deduct.type]/8's T[i]: the value of the non-type
   template-parameter parameter deduced from an array's bound */
/* the integral value v of type from as one of type to, when it is
   representable there (no narrowing, [expr.const]/10); values are kept
   sign-extended to 64 bits */
bool SemanticAnalysis::integral_value_converts(uint64_t v, QualifiedType from,
                                               QualifiedType to,
                                               uint64_t &out) const
{
    if (!is_integral(from) || !is_integral(to))
        return false;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    FundamentalType f = fundamental_of(from);
    FundamentalType t = fundamental_of(to);
    /* [impl.clang]: to bool, a value 0 or 1 (template<bool B> struct
       U<B> matches U<1> of an unsigned char parameter, not U<2>) */
    if (t == FundamentalType::Bool) {
        if (v > 1)
            return false;
        out = v;
        return true;
    }
    bool from_signed =
        fundamental_type_is_signed(b, f) && f != FundamentalType::Bool;
    bool negative = from_signed && static_cast<int64_t>(v) < 0;
    uint32_t width = fundamental_type_width(b, t);
    bool to_signed = fundamental_type_is_signed(b, t);
    if (width > 64)
        return false;
    if (negative) {
        if (!to_signed)
            return false;
        if (width < 64 &&
            static_cast<int64_t>(v) < -(static_cast<int64_t>(1) << (width - 1)))
            return false;
    } else {
        uint32_t magnitude = width;
        if (to_signed)
            magnitude--;
        if (magnitude < 64 && v >> magnitude)
            return false;
    }
    out = v;
    return true;
}

bool SemanticAnalysis::deduce_bound(sema::Declared parameter, uint64_t bound,
                                    OwnedArray<TemplateArgument> &deduced,
                                    OwnedArray<bool> &set,
                                    FundamentalType source_type)
{
    uint64_t i = entity_table[parameter].value;
    QualifiedType to = entity_table[parameter].type;
    if (i >= deduced.size())
        return false;
    /* [temp.deduct.type]/20: "the type of the value is std::size_t" for
       "the type of a non-type template-parameter that is a type
       template-parameter T" (T i in T[i]): T is deduced as the array
       bound's type, std::size_t ([dcl.array]/1), or bool for noexcept(B) */
    const struct Type declared = type_table[to.unqualified()];
    /* [dcl.type.auto.deduct]: template <auto B>, deduced from the value */
    if (declared.kind == Type::Kind::Placeholder &&
        source_type != FundamentalType::None)
        to = QualifiedType::make(type_table.fundamental(source_type), cv_none);
    if (declared.kind == Type::Kind::TemplateParameter) {
        auto t = static_cast<uint32_t>(entity_table[declared.entity].value);
        if (t >= deduced.size())
            return false;
        FundamentalType deduced_fundamental = size_fundamental_type();
        if (source_type != FundamentalType::None)
            deduced_fundamental = source_type;
        QualifiedType value_type = QualifiedType::make(
            type_table.fundamental(deduced_fundamental), cv_none);
        /* (T already deduced from elsewhere, as int from b({1, 2, 3})
           in clang's SemaTemplate/deduction.cpp: the bound converts to it) */
        if (set[t]) {
            to = deduced[t].type;
        } else {
            deduced[t].type = value_type;
            set[t] = true;
            to = value_type;
        }
    }
    if (!is_integral(to))
        return false;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    FundamentalType f = fundamental_of(to);
    if (source_type == FundamentalType::Bool && f != FundamentalType::Bool)
        return false;
    uint32_t width = fundamental_type_width(b, f);
    if (fundamental_type_is_signed(b, f))
        width--;
    if (f == FundamentalType::Bool)
        width = 1;
    if (width < 64 && bound >> width)
        return false;
    TemplateArgument value;
    value.kind = TemplateArgument::KindT::Value;
    value.type = QualifiedType::make(to.unqualified(), cv_none);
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
static bool deduction_may_succeed(const Types &table, QualifiedType p,
                                  QualifiedType a)
{
    /* (no conversion turns a pointer into a pointer to member, at any
       level: [conv.ptr], [conv.mem], [conv.qual]) */
    for (QualifiedType x = p, y = a;;) {
        Type::Kind xk = table[x.unqualified()].kind;
        Type::Kind yk = table[y.unqualified()].kind;
        bool x_pointer =
            xk == Type::Kind::Pointer || xk == Type::Kind::PointerToMember;
        bool y_pointer =
            yk == Type::Kind::Pointer || yk == Type::Kind::PointerToMember;
        if (!x_pointer || !y_pointer)
            break;
        if (xk != yk)
            return false;
        x = table[x.unqualified()].operand;
        y = table[y.unqualified()].operand;
        /* (the cv-qualifier and ref-qualifier of a member function are
           part of its type: only noexcept converts, [conv.fctptr]) */
        if (xk == Type::Kind::PointerToMember &&
            table[x.unqualified()].kind == Type::Kind::Function &&
            table[y.unqualified()].kind == Type::Kind::Function &&
            (table[x.unqualified()].function_cv !=
                 table[y.unqualified()].function_cv ||
             table[x.unqualified()].function_ref !=
                 table[y.unqualified()].function_ref))
            return false;
        /* (nor a pointer to a data member into one to a member function:
           [conv.mem]) */
        if (xk == Type::Kind::PointerToMember &&
            (table[x.unqualified()].kind == Type::Kind::Function) !=
                (table[y.unqualified()].kind == Type::Kind::Function) &&
            table[x.unqualified()].kind != Type::Kind::TemplateParameter &&
            table[y.unqualified()].kind != Type::Kind::TemplateParameter)
            return false;
    }
    /* (no conversion turns a function pointer into a pointer to a class type
       or vice versa: [conv.ptr]) */
    if ((table[p.unqualified()].kind == Type::Kind::Pointer &&
         table[a.unqualified()].kind == Type::Kind::Pointer) &&
        ((table[table[p.unqualified()].operand.unqualified()].kind ==
              Type::Kind::Function &&
          table[table[a.unqualified()].operand.unqualified()].kind ==
              Type::Kind::ClassType) ||
         (table[table[p.unqualified()].operand.unqualified()].kind ==
              Type::Kind::ClassType &&
          table[table[a.unqualified()].operand.unqualified()].kind ==
              Type::Kind::Function)))
        return false;
    const struct Type &ar = table[a.unqualified()];
    const struct Type &pr = table[p.unqualified()];
    /* (/4.3 needs P a class, a simple-template-id, or a pointer to one;
       /4.2 a pointer P for a pointer A) */
    if (ar.kind == Type::Kind::ClassType)
        return pr.kind == Type::Kind::Dependent;
    if (ar.kind == Type::Kind::Dependent)
        return true;
    /* [temp.deduct.call]/4.3: only a class (or a pointer to one) has a
       base to deduce from: P a template-id never matches an array, a
       function (std::fixed against const basic_string<C, T, A>&) or a
       scalar A */
    if (pr.kind == Type::Kind::Dependent &&
        (ar.kind == Type::Kind::Array || ar.kind == Type::Kind::Function ||
         ar.kind == Type::Kind::Fundamental ||
         ar.kind == Type::Kind::Enumeration || is_vector_kind(ar.kind)))
        return false;
    if (ar.kind == Type::Kind::Pointer) {
        Type::Kind k = table[ar.operand.unqualified()].kind;
        /* (nor a pointer to a template-id, or to a const or volatile T, a
           function's address: a function type has no cv-qualifiers) */
        if (k == Type::Kind::Function && pr.kind == Type::Kind::Pointer) {
            Type::Kind pointee = table[pr.operand.unqualified()].kind;
            if (pointee == Type::Kind::Dependent ||
                (pointee == Type::Kind::TemplateParameter && pr.operand.cv()))
                return false;
        }
        /* (a pointer to a function of another parameter count, neither
           variadic nor with a pack: R (*)() against Ad (*)(const M &),
           clang's makeMatcherAutoMarshall overloads) */
        if (k == Type::Kind::Function && pr.kind == Type::Kind::Pointer &&
            table[pr.operand.unqualified()].kind == Type::Kind::Function) {
            const struct Type &pf = table[pr.operand.unqualified()];
            const struct Type &af = table[ar.operand.unqualified()];
            bool pack = false;
            for (QualifiedType x : table.parameters(pr.operand.unqualified()))
                pack |=
                    table[x.unqualified()].kind == Type::Kind::PackExpansion;
            if (!pack && !pf.variadic && !af.variadic &&
                pf.parameter_count != af.parameter_count)
                return false;
            /* (no conversion changes a function pointer's parameter or
               return types, whatever they name: R (*)(B1) deduced as
               void (*)(long) against long (*)(long), boost's
               bind<void>(f_1, _1); only plain types and parameters, a
               non-deduced context is another matter) */
            /* (a template-id return type against a scalar one: arg<I> (*)()
               against void (*)(), boost's ref_compare) */
            const Type::Kind ark = table[af.operand.unqualified()].kind;
            if (table[pf.operand.unqualified()].kind == Type::Kind::Dependent &&
                (ark == Type::Kind::Fundamental ||
                 ark == Type::Kind::Enumeration))
                return false;
            if (!pack && !pf.variadic && !af.variadic) {
                bool plain = true;
                OwnedArray<QualifiedType> parts;
                parts.append(pf.operand);
                for (QualifiedType x :
                     table.parameters(pr.operand.unqualified()))
                    parts.append(x);
                for (QualifiedType x : parts) {
                    const Type::Kind xk = table[x.unqualified()].kind;
                    plain = plain && (xk == Type::Kind::TemplateParameter ||
                                      xk == Type::Kind::Fundamental ||
                                      xk == Type::Kind::ClassType ||
                                      xk == Type::Kind::Enumeration);
                }
                if (plain)
                    return false;
            }
            /* ([conv.fctptr]/1 converts only noexcept to potentially
               throwing: a pointer to a noexcept function P never takes a
               throwing function, boost::bind's noexcept overloads) */
            if (pf.non_throwing && !pf.dependent_noexcept && !af.non_throwing &&
                !af.dependent_noexcept)
                return false;
        }
        /* (a pointer to a function never takes a pointer to a scalar:
           "text" against R &(*)(S &), boost.test's manipulator overloads) */
        if ((k == Type::Kind::Fundamental || k == Type::Kind::Enumeration) &&
            pr.kind == Type::Kind::Pointer &&
            table[pr.operand.unqualified()].kind == Type::Kind::Function)
            return false;
        /* (a T** never matches a pointer to a class or function: no
           conversion adds a level of pointer) */
        if ((k == Type::Kind::ClassType || k == Type::Kind::Function ||
             k == Type::Kind::Dependent) &&
            pr.kind == Type::Kind::Pointer &&
            table[pr.operand.unqualified()].kind == Type::Kind::Pointer)
            return false;
        /* (a T* that does not deduce from a class or function pointer: a T
           deduced otherwise elsewhere, no base to try) */
        if ((k == Type::Kind::ClassType || k == Type::Kind::Function) &&
            pr.kind == Type::Kind::Pointer &&
            table[pr.operand.unqualified()].kind ==
                Type::Kind::TemplateParameter)
            return false;
        /* (a pointer to a class or function does not convert to a pointer
           to an array: first_scalar(T (*)[N]) against a class pointer) */
        if ((k == Type::Kind::ClassType || k == Type::Kind::Function) &&
            pr.kind == Type::Kind::Pointer &&
            table[pr.operand.unqualified()].kind == Type::Kind::Array)
            return false;
        if (k == Type::Kind::ClassType || k == Type::Kind::Function ||
            k == Type::Kind::Dependent)
            return pr.kind == Type::Kind::Pointer ||
                   pr.kind == Type::Kind::Dependent;
    }
    switch (pr.kind) {
    case Type::Kind::TemplateParameter:
    case Type::Kind::Fundamental:
    case Type::Kind::Enumeration:
    case Type::Kind::Array:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::BitInt:
    case Type::Kind::ExtVector:
    case Type::Kind::Vector:
    case Type::Kind::Matrix:
        return false;
    case Type::Kind::PointerToMember: {
        /* (no conversion makes a pointer to member of another type) */
        if (ar.kind == Type::Kind::Dependent)
            return true;
        if (ar.kind != Type::Kind::PointerToMember)
            return false;
        /* [temp.deduct.call]/4.2: only a function pointer conversion (a
           noexcept member function) or a qualification conversion (a data
           member) can make A match P: a member function that may throw
           and did not deduce never does (V8's GenericTemporalToString
           overloads by the member function's return type) */
        const struct Type &member = table[ar.operand.unqualified()];
        return member.kind != Type::Kind::Function || member.non_throwing;
    }
    case Type::Kind::Pointer: {
        /* (A with fewer levels of pointers than P never matches it) */
        QualifiedType x = p, y = a;
        while (table[x.unqualified()].kind == Type::Kind::Pointer &&
               table[y.unqualified()].kind == Type::Kind::Pointer) {
            x = table[x.unqualified()].operand;
            y = table[y.unqualified()].operand;
        }
        if (table[x.unqualified()].kind == Type::Kind::Pointer) {
            Type::Kind k = table[y.unqualified()].kind;
            return k == Type::Kind::ClassType || k == Type::Kind::Dependent ||
                   k == Type::Kind::Function;
        }
        /* (a pointer to an array takes only a pointer to an array, however
           the pointers above it differ: T (*)[N] against int *, boost's
           first_scalar overloads) */
        if (table[x.unqualified()].kind == Type::Kind::Array) {
            Type::Kind k = table[y.unqualified()].kind;
            return k == Type::Kind::Array || k == Type::Kind::Dependent ||
                   k == Type::Kind::TemplateParameter;
        }
        Type::Kind k = table[pr.operand.unqualified()].kind;
        return k != Type::Kind::TemplateParameter &&
               k != Type::Kind::Fundamental && k != Type::Kind::Enumeration;
    }
    default:
        return true;
    }
}

/* to = from: the deduced values and which are set, saved before a match
   that may fail partway */
template <typename T>
static void copy_deduction(const OwnedArray<T> &from,
                           const OwnedArray<bool> &from_set, OwnedArray<T> &to,
                           OwnedArray<bool> &to_set)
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
QualifiedType SemanticAnalysis::qualified_argument(QualifiedType p,
                                                   QualifiedType a,
                                                   bool &blocked)
{
    blocked = false;
    OwnedArray<Qualifiers> cvs;
    /* (a level that is a pointer to member keeps A's class, its own
       deduced against P's by the match after) */
    OwnedArray<Optional<sema::Declared>> classes;
    bool added = false, constant = true;
    QualifiedType x = p, y = a;
    for (;;) {
        Type::Kind xk = type_table[x.unqualified()].kind;
        Type::Kind yk = type_table[y.unqualified()].kind;
        if (xk != yk ||
            (xk != Type::Kind::Pointer && xk != Type::Kind::PointerToMember))
            break;
        Optional<sema::Declared> member_of;
        if (yk == Type::Kind::PointerToMember)
            member_of = declared_or_none(type_table[y.unqualified()].entity);
        classes.append(member_of);
        x = type_table[x.unqualified()].operand;
        y = type_table[y.unqualified()].operand;
        Qualifiers cv = y.cv() | x.cv();
        if (cv != y.cv()) {
            if (!constant) {
                blocked = true;
                return {};
            }
            added = true;
        }
        constant = constant && cv.has(cv_const);
        cvs.append(cv);
    }
    /* (pointers to functions, whose type takes no cv-qualifiers, are not
       ordered after it yet: left refused) */
    if (!added || cvs.size() < 2 ||
        type_table[y.unqualified()].kind == Type::Kind::Function)
        return {};
    QualifiedType t = QualifiedType::make(y.unqualified(), cvs.back());
    for (size_t i = cvs.size(); i-- > 0;) {
        Qualifiers cv = a.cv();
        if (i)
            cv = cvs[i - 1];
        if (classes[i])
            t = QualifiedType::make(
                type_table.pointer_to_member(index_of(classes[i]), t), cv);
        else
            t = QualifiedType::make(type_table.pointer_to(t), cv);
    }
    return t;
}

/* [temp.deduct.call]/4.3: "If P is a class and P has the form
   simple-template-id, then the transformed A can be a derived class D of
   the deduced A." The same alternative applies to pointers to these
   classes. /5: "If there is more than one possible deduced A, the type
   deduction fails." */
int SemanticAnalysis::deduce_from_base(QualifiedType p, QualifiedType a,
                                       OwnedArray<TemplateArgument> &deduced,
                                       OwnedArray<bool> &set)
{
    const struct Type &parameter = type_table[p.unqualified()];
    const struct Type &argument = type_table[a.unqualified()];
    if (parameter.kind == Type::Kind::Pointer &&
        argument.kind == Type::Kind::Pointer) {
        p = parameter.operand;
        a = argument.operand;
    }
    const struct Type &pr = type_table[p.unqualified()];
    const struct Type &ar = type_table[a.unqualified()];
    /* [temp.deduct.call]/4.3 allows one pointer level: a second one, P and
       A pointers to pointers (F<T> ** against X **), no class derives from
       a class template's specialization through a pointer to a pointer */
    if (pr.kind == Type::Kind::Pointer && ar.kind == Type::Kind::Pointer &&
        parameter.kind == Type::Kind::Pointer &&
        argument.kind == Type::Kind::Pointer &&
        type_table[pr.operand.unqualified()].kind == Type::Kind::Dependent &&
        entity_table[type_table[pr.operand.unqualified()].entity].instantiation)
        return 0;
    if (pr.kind != Type::Kind::Dependent ||
        !entity_table[pr.entity].instantiation)
        return -1;
    /* (an arithmetic, vector, enumeration, pointer, pointer-to-member, array
       or function A is no class, nor derived from one. The one pointer level allowed by /4.3
       has already been removed. */
    if (ar.kind == Type::Kind::Fundamental ||
        ar.kind == Type::Kind::Enumeration || ar.kind == Type::Kind::Pointer ||
        ar.kind == Type::Kind::PointerToMember ||
        ar.kind == Type::Kind::Array || ar.kind == Type::Kind::Function ||
        is_vector_kind(ar.kind))
        return 0;
    if (ar.kind != Type::Kind::ClassType)
        return -1;
    /* (a class declared and not defined is no derived class here; a
       specialization's bases are known once it is complete,
       [temp.deduct.call]/4.3 looking for one) */
    const sema::Class argument_class = class_of(a);
    if (!argument_class.defined() && argument_class.instantiated())
        require_complete(argument_class);
    if (!argument_class.defined()) {
        if (!argument_class.instantiated() && !argument_class.complete())
            return 0;
        /* (a specialization of a template that has no definition, boost
           python's null_ok<T> declared and used only as a pointer, can
           never be complete: no bases) */
        if (entity_table[argument_class.index()].instantiation &&
            !entity_table[instantiations
                              .at_index(entity_table[argument_class.index()]
                                            .instantiation.index())
                              .template_entity]
                 .defined)
            return 0;
        return -1;
    }
    int found = 0;
    OwnedArray<TemplateArgument> result;
    OwnedArray<bool> result_set;
    for (sema::Base base : argument_class.bases()) {
        QualifiedType b =
            QualifiedType::make(base.type().unqualified(), a.cv());
        /* each attempt, direct or through b's bases, starts from the
           values before it: a failed match may have set some */
        OwnedArray<TemplateArgument> values;
        OwnedArray<bool> given;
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
bool SemanticAnalysis::class_parameter_of_guide(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind != Type::Kind::TemplateParameter)
        return false;
    const Entity &e = entity_table[r.entity];
    if (!e.template_record ||
        e.template_record.number() > function_templates.size())
        return false;
    const FunctionTemplate &guide = function_templates[e.template_record];
    if (!guide.implicit_guide)
        return false;
    return e.value < function_templates[guide.guide_of].parameter_count;
}

/* [temp.deduct.call]/2-3: the P and A deduce_type compares, for a
   parameter of type p and an argument of type a and value category c */
void SemanticAnalysis::adjust_call_deduction(QualifiedType &p, QualifiedType &a,
                                             ValueCategory c)
{
    const struct Type argument = type_table[a.unqualified()];
    const struct Type pr = type_table[p.unqualified()];
    if (pr.kind == Type::Kind::RvalueReference &&
        type_table[pr.operand.unqualified()].kind ==
            Type::Kind::TemplateParameter &&
        !pr.operand.cv() && c == ValueCategory::Lvalue &&
        !class_parameter_of_guide(pr.operand)) {
        /* [temp.deduct.call]/3: "A forwarding reference is an rvalue
           reference to a cv-unqualified template parameter ... If P
           is a forwarding reference and the argument is an lvalue,
           the type "lvalue reference to A" is used in place of A for
           type deduction." */
        p = pr.operand;
        a = QualifiedType::make(type_table.lvalue_reference_to(a), cv_none);
    } else if (pr.kind == Type::Kind::LvalueReference ||
               pr.kind == Type::Kind::RvalueReference) {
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
        if (argument.kind == Type::Kind::Array)
            a = QualifiedType::make(type_table.pointer_to(argument.operand),
                                    cv_none);
        else if (argument.kind == Type::Kind::Function)
            a = QualifiedType::make(type_table.pointer_to(a), cv_none);
        else
            a = QualifiedType::make(a.unqualified(), cv_none);
        p = QualifiedType::make(p.unqualified(), cv_none);
    }
}

/* the template parameter pack of ft that P names, found by deducing A
   against it alone: wanted if it names that one or no pack */
uint32_t SemanticAnalysis::pattern_pack(const FunctionTemplate &ft,
                                        QualifiedType p, QualifiedType a,
                                        size_t count, uint32_t wanted)
{
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (size_t i = 0; i < count; i++) {
        values.append(TemplateArgument());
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
int SemanticAnalysis::deduce_from_braced_list(
    QualifiedType p, const ExpressionMeaning &m,
    OwnedArray<TemplateArgument> &deduced, OwnedArray<bool> &set,
    uint32_t first_deducible, bool &unknown)
{
    unknown = false;
    const struct Type *pt = &type_table[p.unqualified()];
    if (pt->kind == Type::Kind::LvalueReference ||
        pt->kind == Type::Kind::RvalueReference)
        pt = &type_table[pt->operand.unqualified()];
    const struct Type pr = *pt;
    QualifiedType element;
    bool bound_parameter = false;
    if (pr.kind == Type::Kind::Dependent &&
        entity_table[pr.entity].instantiation) {
        sema::Declared t = specialized_template(pr.entity).value();
        if (!named(t, "initializer_list") ||
            !declaring_scope(t).std_namespace() ||
            specialization_argument_count(declared_of(pr.entity)) != 1)
            return 0;
        const TemplateArgument &x =
            specialization_template_argument(declared_of(pr.entity), 0);
        if (x.kind != TemplateArgument::KindT::Type)
            return 0;
        element = x.type;
    } else if (pr.kind == Type::Kind::Array) {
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
        pr.kind == Type::Kind::Array && !depends_on_parameter_from(element, 0);
    uint32_t elements = m.braced_count;
    for (uint32_t k = 0; k < elements; k++) {
        const ExpressionMeaning &e = braced_elements[m.braced_first + k];
        if (converted) {
            if (concrete && e.node &&
                implicit_conversion_sequence(e, element, true).kind ==
                    ConversionSequence::Form::Bad)
                return -1;
            continue;
        }
        QualifiedType pp = element;
        QualifiedType a = e.type;
        const struct Type ar = type_table[a.unqualified()];
        if (!e.node && ar.kind == Type::Kind::None) {
            /* [temp.deduct.type]/5.6: a nested list is non-deduced unless
               P' is itself std::initializer_list or an array, which is
               not analysed */
            const struct Type er = type_table[element.unqualified()];
            if (er.kind == Type::Kind::Array ||
                (er.kind == Type::Kind::Dependent &&
                 entity_table[er.entity].instantiation)) {
                /* P' is an array or std::initializer_list: the nested
                   list deduces against it in turn */
                if (!e.braced_known) {
                    unknown = true;
                    return 0;
                }
                int nested = deduce_from_braced_list(element, e, deduced, set,
                                                     first_deducible, unknown);
                if (unknown || nested < 0)
                    return nested;
            }
            continue;
        }
        if (ar.kind == Type::Kind::None || ar.kind == Type::Kind::Placeholder ||
            ar.kind == Type::Kind::Dependent) {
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
        !deduce_bound(declared_of(pr.entity), m.braced_count, deduced, set))
        return -1;
    return 1;
}

/*
 * The parameters a function parameter pack of pattern T, const T &, T & or
 * T && expands to when T is the last template parameter, a pack that the
 * explicit template arguments give from its position on: one parameter of
 * each element's type.  False for any other pattern or pack.
 */
bool SemanticAnalysis::explicit_pack_parameters(
    const FunctionTemplate &ft, QualifiedType expansion,
    const OwnedArray<TemplateArgument> &explicit_arguments,
    OwnedArray<QualifiedType> &parameters)
{
    QualifiedType pattern = type_table[expansion.unqualified()].operand;
    const struct Type &outer = type_table[pattern.unqualified()];
    bool lvalue = outer.kind == Type::Kind::LvalueReference;
    bool rvalue = outer.kind == Type::Kind::RvalueReference;
    QualifiedType named = pattern;
    if (lvalue || rvalue)
        named = outer.operand;
    const struct Type &t = type_table[named.unqualified()];
    if (t.kind != Type::Kind::TemplateParameter || !t.entity ||
        !ft.parameter_count)
        return false;
    /* (a pack that is not the last template parameter takes all the
       explicit arguments from its position: none is left for those
       after it, which are then deduced) */
    auto pack = static_cast<uint32_t>(entity_table[t.entity].value);
    if (pack >= ft.parameter_count ||
        !template_parameter_is_pack(ft.first_parameter + pack) ||
        explicit_arguments.size() <= pack)
        return false;
    for (size_t j = pack; j < explicit_arguments.size(); j++) {
        const TemplateArgument &a = explicit_arguments[j];
        if (a.kind != TemplateArgument::KindT::Type)
            return false;
        QualifiedType element = add_cv(a.type, named.cv());
        if (lvalue)
            element = QualifiedType::make(
                type_table.lvalue_reference_to(element), cv_none);
        else if (rvalue)
            element = QualifiedType::make(
                type_table.rvalue_reference_to(element), cv_none);
        parameters.append(element);
    }
    return true;
}

AnalysisResult SemanticAnalysis::deduce_from_call(
    SyntaxRef at, TemplateRef function_template,
    CheckedSpan<const ExpressionMeaning> arguments,
    OwnedArray<TemplateArgument> &deduced, Optional<bool &> failed)
{
    auto count = arguments.size();
    size_t explicit_count = deduced.size();
    if (failed)
        failed.value() = false;
    const struct FunctionTemplate &ft = function_templates[function_template];
    QualifiedType type = entity_table[ft.entity].type;
    const struct Type f = type_table[type.unqualified()];
    /* [temp.deduct.call]/1: "When a function parameter pack appears in a
       non-deduced context ([temp.deduct.type]), the type of that pack is
       never deduced", as one before the last parameter does
       ([temp.deduct.type]/5.7); [temp.arg.explicit]/4 makes a pack not
       otherwise deduced empty: with no explicit arguments it takes none of
       the call's, so the parameters are those without it */
    OwnedArray<QualifiedType> parameters;
    {
        CheckedSpan<const QualifiedType> declared =
            type_table.parameters(type.unqualified());
        for (uint32_t i = 0; i < f.parameter_count; i++) {
            if (i + 1 < f.parameter_count &&
                type_table[declared[i].unqualified()].kind ==
                    Type::Kind::PackExpansion) {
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
    auto parameter_count = parameters.size();
    /* [temp.deduct.call]/1: "For a function parameter pack that occurs at
       the end of the parameter-declaration-list, deduction is performed
       for each remaining argument of the call, taking the type P of the
       declarator-id of the function parameter pack as the corresponding
       function template parameter type.  Each deduction deduces template
       arguments for subsequent positions in the template parameter packs
       expanded by the function parameter pack." */
    uint32_t fixed = parameter_count;
    if (fixed && type_table[parameters[fixed - 1].unqualified()].kind ==
                     Type::Kind::PackExpansion)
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
        return AnalysisResult::WellFormed;
    }
    /* the first template parameter pack, wherever it is ([temp.param]/14:
       the parameters after it deduced or with defaults) */
    uint32_t pack = ft.parameter_count;
    for (uint32_t i = ft.parameter_count; i-- > 0;) {
        uint32_t size = 0;
        /* (one expanded from an enclosing pack, its arguments already
           grouped, takes no more) */
        if (template_parameter_is_pack(ft.first_parameter + i) &&
            !(i < deduced.size() &&
              expanded_pack_size(function_template, i, size)))
            pack = i;
    }
    /* [temp.arg.explicit]/3: "A template argument list may be specified
       when referring to a specialization of a function template"; /6:
       "The template argument list shall not specify more
       template-arguments than there are corresponding
       template-parameters" (clang: no candidate) */
    auto specified = deduced.size();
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
        return AnalysisResult::WellFormed;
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
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        TemplateArgument v;
        if (i < given)
            v = deduced[i];
        values.append(v);
        set.append(i < given);
    }
    /* (... with no function parameter pack, where another parameter,
       tuple<Ts...>, deduces the pack: deduced whole, then held against
       the specified elements) */
    bool extended = false;
    TemplateParameterParts pack_form;
    if (given < specified && !explicit_prefix && fixed == parameter_count &&
        !later_pack &&
        template_parameter_form(
            template_parameter_nodes[ft.first_parameter + pack], pack_form) &&
        pack_form.type)
        for (uint32_t i = 0; i < parameter_count; i++)
            extended = extended || deduces_parameter_from(parameters[i], pack);
    if (given < specified && !explicit_prefix && !extended) {
        values[pack] = make_pack({&deduced[pack], specified - pack});
        set[pack] = true;
    }
    /* A specified pack occupies one template parameter, regardless of
       the number of explicit arguments it takes. */
    uint32_t first_deducible = given + (given < specified);
    if (explicit_prefix || extended)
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
        QualifiedType pattern =
            type_table[parameters[fixed].unqualified()].operand;
        for (uint32_t i = ft.parameter_count; i > first_deducible; i--)
            if (template_parameter_is_pack(ft.first_parameter + i - 1) &&
                depends_on_parameter_from(pattern, i - 1) &&
                !depends_on_parameter_from(pattern, i)) {
                fpack = i - 1;
                break;
            }
    }
    OwnedArray<TemplateArgument> elements;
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
        QualifiedType p;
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
                return AnalysisResult::WellFormed;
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
                return AnalysisResult::WellFormed;
            }
            continue;
        }
        QualifiedType a = arguments[i].type;
        const struct Type ar = type_table[a.unqualified()];
        if (!arguments[i].node && ar.kind == Type::Kind::None)
            /* [temp.deduct.call]/1, [temp.deduct.type]/5.6: a
               braced-init-list is a non-deduced context when P is not
               std::initializer_list or an array */
            continue;
        if (ar.kind == Type::Kind::None || ar.kind == Type::Kind::Placeholder ||
            ar.kind == Type::Kind::Dependent)
            return not_supported_because(at, "temp.deduct.call",
                                         "an argument of no, placeholder or "
                                         "dependent type in deduction");
        bool reference =
            type_table[p.unqualified()].kind == Type::Kind::LvalueReference ||
            type_table[p.unqualified()].kind == Type::Kind::RvalueReference;
        /* [over.match.class.deduct]/1.1, [temp.deduct.call]/3: the T&& of
           an implicit guide, T a parameter of the class template, is no
           forwarding reference: T is deduced from the argument's type, and
           an lvalue cannot bind to the Error&& that results ([dcl.init.ref]
           /5.4), so the guide is no candidate (and the class it would name
           is not instantiated) */
        if (failed && reference &&
            type_table[p.unqualified()].kind == Type::Kind::RvalueReference &&
            type_table[type_table[p.unqualified()].operand.unqualified()]
                    .kind == Type::Kind::TemplateParameter &&
            !type_table[p.unqualified()].operand.cv() &&
            arguments[i].category == ValueCategory::Lvalue &&
            type_table[a.unqualified()].kind != Type::Kind::Function &&
            class_parameter_of_guide(type_table[p.unqualified()].operand)) {
            guide_lvalue_rejections++;
            failed.value() = true;
            return AnalysisResult::WellFormed;
        }
        adjust_call_deduction(p, a, arguments[i].category);
        /* [temp.deduct.call]/4.1: "the transformed A can be more
           cv-qualified than the deduced A": an array's cv-qualifiers are its
           elements' ([basic.type.qualifier]/3), which the match below
           compares as types */
        /* (a pointer's own too: const T *const & takes an int *) */
        if (reference &&
            type_table[p.unqualified()].kind ==
                type_table[a.unqualified()].kind &&
            (type_table[p.unqualified()].kind == Type::Kind::Array ||
             type_table[p.unqualified()].kind == Type::Kind::Pointer) &&
            !cv_of(type_table, a).without(cv_of(type_table, p)))
            a = add_cv(a, cv_of(type_table, p));
        /* a parameter that does not match: deduction fails, which
           overload resolution of the function templates of the name and
           its other functions decides; neither is analysed yet */
        uint32_t unknowns = deduction_unknowns;
        uint32_t mismatches = deduction_value_type_mismatches;
        if (i < fixed) {
            OwnedArray<TemplateArgument> before;
            OwnedArray<bool> before_set;
            copy_deduction(values, set, before, before_set);
            if (deduce_type(p, a, values, set))
                continue;
            if (deduction_unknowns != unknowns)
                return not_supported_because(
                    at, "temp.deduct.type",
                    "a call argument whose deduction against the parameter is "
                    "unknown");
            copy_deduction(before, before_set, values, set);
            bool blocked = false;
            QualifiedType qualified = qualified_argument(p, a, blocked);
            if (qualified.bits && deduce_type(p, qualified, values, set))
                continue;
            copy_deduction(before, before_set, values, set);
            /* [temp.deduct.call]/4.2: "The transformed A can be another
               pointer or pointer-to-member type that can be converted to
               the deduced A via a function pointer conversion"
               ([conv.fctptr]): a pointer to a noexcept function (glibc's
               strtof) against N (*)(const char *, char **) */
            /* (not where the noexcept is deduced: two arguments that
               deduce it differently conflict) */
            QualifiedType throwing = throwing_function_pointer(a);
            if (throwing.bits && !deduces_noexcept(p, explicit_count) &&
                deduce_type(p, throwing, values, set))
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
            /* (a chain of pointers whose qualification conversion is
               impossible: no deduced A is reached, [temp.deduct.call]/4.2,
               cwg522's b2a) */
            if (failed && blocked && base <= 0) {
                failed.value() = true;
                return AnalysisResult::WellFormed;
            }
            if (!failed ||
                (base < 0 && deduction_may_succeed(type_table, p, a)))
                return not_supported_because(at, "temp.deduct.call",
                                             "a call argument that does not "
                                             "deduce against its parameter");
            failed.value() = true;
            return AnalysisResult::WellFormed;
        }
        /* (a template with several packs, <class... T, class... Args>:
           the one the pattern names, deducing it into nothing) */
        if (elements.empty() && later_pack)
            fpack = pattern_pack(ft, p, a, values.size(), fpack);
        /* the pack's next element, the other parameters the pattern names
           the same in each */
        OwnedArray<TemplateArgument> one;
        OwnedArray<bool> one_set;
        for (uint32_t k = 0; k < values.size(); k++) {
            /* (what another parameter deduced for the pack is not this
               element's: compared as a whole below) */
            if (k == fpack)
                one.append(TemplateArgument());
            else
                one.append(values[k]);
            one_set.append(set[k] && k != fpack);
        }
        if (fpack >= one.size())
            return not_supported_because(at, "temp.deduct.call",
                                         "a function parameter pack with no "
                                         "template parameter pack to deduce");
        OwnedArray<TemplateArgument> before;
        OwnedArray<bool> before_set;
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
            const struct Type &pattern_type = type_table[p.unqualified()];
            const struct Type &element_type = type_table[a.unqualified()];
            bool same_template = pattern_type.kind == Type::Kind::Dependent &&
                                 pattern_type.entity &&
                                 element_type.kind == Type::Kind::ClassType &&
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
            return AnalysisResult::WellFormed;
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
        OwnedArray<TemplateArgument> flat;
        for (const TemplateArgument &x : elements) {
            TemplateArgument element = x;
            if (x.kind == TemplateArgument::KindT::Pack && x.count == 1)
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
            return AnalysisResult::WellFormed;
        }
    }
    if (fpack < ft.parameter_count && !set[fpack] && !extended) {
        values[fpack] = make_pack({elements.data(), elements.size()});
        set[fpack] = true;
    }
    if (extended) {
        const uint32_t count_specified = specified - pack;
        if (!set[pack]) {
            values[pack] = make_pack({&deduced[pack], count_specified});
            set[pack] = true;
        }
        bool agrees = values[pack].kind == TemplateArgument::KindT::Pack &&
                      values[pack].count != UINT32_MAX &&
                      values[pack].count >= count_specified;
        for (uint32_t i = 0; agrees && i < count_specified; i++)
            agrees =
                pack_arguments[values[pack].value + i] == deduced[pack + i];
        if (!agrees) {
            if (!failed)
                return not_supported_because(
                    at, "temp.arg.explicit",
                    "a pack deduced against its explicit elements");
            failed.value() = true;
            return AnalysisResult::WellFormed;
        }
    }
    /* [temp.deduct]/5: "If a template argument has not been deduced and
       its corresponding template parameter has a default argument, the
       template argument is determined by substituting the template
       arguments determined for preceding template parameters into the
       default argument"; /1's "all of the template arguments shall have
       values" otherwise */
    if (failed) {
        for (auto [i, parameter_node] : enumerate(template_parameter_nodes.run(
                 ft.first_parameter, ft.parameter_count))) {
            if (set[i])
                continue;
            SyntaxRef node = parameter_node;
            TemplateParameterParts form;
            if (!template_parameter_form(node, form) ||
                !(form.has_default || form.pack)) {
                failed.value() = true;
                return AnalysisResult::WellFormed;
            }
        }
    }
    /* (as a candidate's deduction, an ill-formed default fails it) */
    AnalysisResult r = AnalysisResult::WellFormed;
    if (failed) {
        VTRY_SET(r, substituted_default_template_arguments(
                        at, function_template, values, set, failed.value()));
        if (failed.value())
            return AnalysisResult::WellFormed;
    } else {
        VTRY_SET(
            r, default_template_arguments(at, function_template, values, set));
    }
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
        return AnalysisResult::WellFormed;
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
            QualifiedType p = parameters[i];
            /* (to a scalar type alone, from a scalar or a class: the
               conversions to classes, through constructor templates, are
               left to the call) */
            if (depends_on_template_parameter(p) ||
                !scalar_type(p.unqualified()) ||
                !(scalar_type(arguments[i].type.unqualified()) ||
                  type_table[arguments[i].type.unqualified()].kind ==
                      Type::Kind::ClassType))
                continue;
            /* (a class's through its conversion functions) */
            bool of_class = type_table[arguments[i].type.unqualified()].kind ==
                            Type::Kind::ClassType;
            ConversionSequence s =
                implicit_conversion_sequence(arguments[i], p, of_class);
            if (s.kind == ConversionSequence::Form::Bad) {
                deduction_argument_failures++;
                failed.value() = true;
                return AnalysisResult::WellFormed;
            }
        }
    deduced.clear();
    for (const TemplateArgument &x : values)
        deduced.append(x);
    return AnalysisResult::WellFormed;
}

/*
 * [temp.deduct.funcaddr]/1: "Template arguments can be deduced from the type
 * specified when taking the address of an overloaded function.  The function
 * template's function type and the specified type are used as the types of P
 * and A, and the deduction is done as described in [temp.deduct.type]";
 * failed (when given) is set when deduction fails, as for a call's.
 */
AnalysisResult SemanticAnalysis::deduce_from_function_type(
    SyntaxRef at, TemplateRef function_template, QualifiedType target,
    OwnedArray<TemplateArgument> &deduced, bool &failed,
    Optional<const OwnedArray<TemplateArgument> &> explicit_arguments,
    Optional<bool &> placeholder_return)
{
    failed = false;
    const struct FunctionTemplate &ft = function_templates[function_template];
    /* [temp.deduct.funcaddr]/2 (via [temp.deduct.type]/5.1): a placeholder
       return type is a non-deduced context; the caller, given
       placeholder_return, finds the return type by instantiating the
       specialization, so the target's return type is compared here only
       where it is not the placeholder's (placeholder_part_of) */
    if (placeholder_return) {
        placeholder_return.value() = false;
        const struct Type pf =
            type_table[entity_table[ft.entity].type.unqualified()];
        if (pf.kind == Type::Kind::Function &&
            contains_placeholder(pf.operand) &&
            type_table[target.unqualified()].kind == Type::Kind::Function) {
            const struct Type tf = type_table[target.unqualified()];
            OwnedArray<QualifiedType> parameters;
            for (uint32_t i = 0; i < tf.parameter_count; i++)
                parameters.append(
                    type_table.parameters(target.unqualified())[i]);
            target = QualifiedType::make(
                type_table.function(placeholder_part_of(pf.operand, tf.operand),
                                    {parameters.data(), parameters.size()},
                                    tf.variadic, tf.non_throwing,
                                    tf.function_cv, tf.function_ref),
                target.cv());
            placeholder_return.value() = true;
        }
    }
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        values.append(TemplateArgument());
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
        if (explicit_arguments.value()[i].kind == TemplateArgument::KindT::Pack)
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
        return AnalysisResult::WellFormed;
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
    for (auto [i, parameter_node] : enumerate(template_parameter_nodes.run(
             ft.first_parameter, ft.parameter_count))) {
        TemplateParameterParts form;
        if (!set[i] && !template_parameter_is_pack(ft.first_parameter + i) &&
            template_parameter_form(parameter_node, form) &&
            !form.has_default) {
            failed = true;
            return AnalysisResult::WellFormed;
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
        for (auto [i, parameter_node] : enumerate(template_parameter_nodes.run(
                 ft.first_parameter, ft.parameter_count))) {
            TemplateParameterParts form;
            if (!set[i] &&
                !template_parameter_is_pack(ft.first_parameter + i) &&
                template_parameter_form(parameter_node, form) &&
                !form.has_default) {
                failed = true;
                return AnalysisResult::WellFormed;
            }
        }
    VTRY(r, substituted_default_template_arguments(at, function_template,
                                                   values, set, failed));
    if (failed)
        return AnalysisResult::WellFormed;
    bool satisfied = true;
    VTRY_SET(r, template_constraints_satisfied(function_template, values,
                                               satisfied));
    if (!satisfied) {
        failed = true;
        return AnalysisResult::WellFormed;
    }
    deduced.clear();
    for (const TemplateArgument &x : values)
        deduced.append(x);
    return AnalysisResult::WellFormed;
}

/* [temp.deduct]/5: the default template arguments of the parameters
   neither given nor deduced, substituted; /8: one that is ill-formed for
   the arguments (an alias template's type-id naming no member, PR15673's
   enable_if<false>::type) fails the deduction */
/* [temp.deduct]/8: an empty non-type pack's type that is no pack
   expansion is substituted all the same (typename T::type...) */
AnalysisResult SemanticAnalysis::empty_pack_types_substitute(
    TemplateRef function_template, const OwnedArray<TemplateArgument> &values,
    const OwnedArray<bool> &set, bool &failed)
{
    const FunctionTemplate ft = function_templates[function_template];
    for (auto [i, parameter_node] : enumerate(template_parameter_nodes.run(
             ft.first_parameter, ft.parameter_count))) {
        TemplateParameterParts form;
        if (!template_parameter_form(parameter_node, form))
            continue;
        /* (after another pack the type may expand it: left alone) */
        if (form.pack && (form.type || form.template_template))
            return AnalysisResult::WellFormed;
        /* (its type may name a parameter before it that only a default
           argument gives, not yet substituted here: left alone) */
        if (!set[i] && !form.pack)
            return AnalysisResult::WellFormed;
        if (!form.pack || !set[i] ||
            values[i].kind != TemplateArgument::KindT::Pack ||
            values[i].count ||
            syntax_parser.keyword_of(tokens[parameter_node.first_token()]) !=
                StandardKeyword::Typename)
            continue;
        SubstitutionMark mark = mark_substitution();
        substituting++;
        QualifiedType type;
        AnalysisResult r = substituted_parameter_type(function_template, i,
                                                      values.data(), type, 0);
        substituting--;
        if (r == AnalysisResult::IllFormed) {
            undo_substitution(mark);
            failed = true;
            return AnalysisResult::WellFormed;
        }
        return r;
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::substituted_default_template_arguments(
    SyntaxRef at, TemplateRef function_template,
    OwnedArray<TemplateArgument> &values, const OwnedArray<bool> &set,
    bool &failed)
{
    /* [temp.deduct]/9: a lambda-expression in a template parameter is not
       part of the immediate context: a default with one is substituted
       as before, its errors not a deduction failure */
    const FunctionTemplate ft = function_templates[function_template];
    OwnedArray<SyntaxElement> pending;
    for (auto [i, parameter_node] : enumerate(template_parameter_nodes.run(
             ft.first_parameter, ft.parameter_count))) {
        TemplateParameterParts form;
        if (!set[i] && template_parameter_form(parameter_node, form) &&
            form.has_default && form.default_argument)
            pending.append(form.default_argument);
    }
    while (!pending.empty()) {
        SyntaxElement x = pending.back();
        pending.resize(pending.size() - 1);
        if (x.is_token())
            continue;
        if (x.is(SyntaxKind::LambdaExpression)) {
            /* (an empty pack whose type needs no default fails before a
               lambda in a later default is substituted) */
            VTRY(early, empty_pack_types_substitute(function_template, values,
                                                    set, failed));
            if (failed)
                return early;
            VTRY(d, default_template_arguments(at, function_template, values,
                                               set));
            return empty_pack_types_substitute(function_template, values, set,
                                               failed);
        }
        for (SyntaxElement child : x.elements())
            pending.append(child);
    }
    SubstitutionMark mark = mark_substitution();
    substituting++;
    AnalysisResult r =
        default_template_arguments(at, function_template, values, set);
    substituting--;
    if (r == AnalysisResult::IllFormed) {
        undo_substitution(mark);
        deduction_default_failures++;
        failed = true;
        return AnalysisResult::WellFormed;
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    /* an empty pack's type may name a default filled in above */
    return empty_pack_types_substitute(function_template, values, set, failed);
}

/*
 * [temp.arg.explicit]/4: the arguments of a template-id naming a function
 * with no call and no target type: those written, then the default
 * template-arguments ([temp.deduct]/5); nothing is left to deduce them
 * from, so one without either, or a pack written, is not analysed.
 */
AnalysisResult SemanticAnalysis::arguments_without_deduction(
    SyntaxRef at, TemplateRef function_template,
    OwnedArray<TemplateArgument> &arguments, bool &failed, bool among_others)
{
    const struct FunctionTemplate ft = function_templates[function_template];
    auto written = arguments.size();
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        uint32_t p = ft.first_parameter + i;
        TemplateArgument v;
        if (i < written) {
            if (template_parameter_is_pack(p)) {
                /* [temp.arg.explicit]/9: the arguments from here on are the
                   pack's */
                OwnedArray<TemplateArgument> rest;
                for (uint32_t k = i; k < written; k++)
                    rest.append(arguments[k]);
                v = make_pack({rest.data(), rest.size()});
            } else {
                v = arguments[i];
            }
        } else {
            TemplateParameterParts form;
            bool formed =
                template_parameter_form(template_parameter_nodes[p], form);
            /* [temp.arg.explicit]/4: a template-id identifies the
               specializations its arguments, with the default ones,
               complete; beside other templates of the name, one they
               leave incomplete is none of them (CWG115) */
            if (formed && among_others && !form.has_default && !form.pack) {
                failed = true;
                return AnalysisResult::WellFormed;
            }
            if (!formed || !(form.has_default || form.pack))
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
    VTRY(r, substituted_default_template_arguments(at, function_template,
                                                   values, set, failed));
    if (failed)
        return AnalysisResult::WellFormed;
    bool satisfied = true;
    VTRY_SET(r, template_constraints_satisfied(function_template, values,
                                               satisfied));
    if (!satisfied) {
        failed = true;
        return AnalysisResult::WellFormed;
    }
    arguments.clear();
    for (const TemplateArgument &x : values)
        arguments.append(x);
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::deduce_from_overload_set(
    SyntaxRef at, QualifiedType p, const ExpressionMeaning &argument,
    OwnedArray<TemplateArgument> &values, OwnedArray<bool> &set,
    Optional<bool &> failed)
{
    QualifiedType ft;
    Optional<sema::Class> member_class;
    QualifiedType referred = p;
    const struct Type &pr = type_table[p.unqualified()];
    if (pr.kind == Type::Kind::LvalueReference ||
        pr.kind == Type::Kind::RvalueReference)
        referred = pr.operand;
    /* [temp.deduct.call]/6 applies to a P of function, function pointer or
       pointer-to-member-function type; an overload set for a P that is a
       template parameter alone deduces nothing (a non-deduced context, as
       clang: its default argument may give it, ExprMutationAnalyzer's
       tryEachMatch<T, F = ...>) */
    if (type_table[referred.unqualified()].kind ==
        Type::Kind::TemplateParameter)
        return AnalysisResult::WellFormed;
    if (!function_target(referred, ft, member_class)) {
        if (!failed)
            return not_supported_because(
                at, "temp.deduct.call",
                "an overload set argument for a parameter of no function type");
        failed.value() = true;
        return AnalysisResult::WellFormed;
    }
    FunctionSet members;
    if (!function_set_at(argument.overload_name, members))
        return not_supported_because(
            at, "temp.deduct.call",
            "an overload set argument whose functions cannot be listed");
    /* (a template-id's set is its specializations, functions trial
       deduction would try: not analysed, CWG115) */
    TokenIndex after = argument.overload_name + 1;
    if (!members.templates.empty() &&
        tokens[after].kind == TokenKind::OperatorOrPunctuator &&
        preprocessing_op_or_punc_primary(tokens[after].op_or_punc) ==
            PreprocessingOpOrPunc::Less)
        return not_supported_because(
            at, "temp.deduct.call",
            "a template-id naming several specializations as the argument "
            "of a parameter of function type");
    if (!members.templates.empty())
        return AnalysisResult::WellFormed;
    /* a pointer to member of a class that depends on a template
       parameter (T::*) has no class entity yet */
    bool member = member_class || type_table[referred.unqualified()].kind ==
                                      Type::Kind::PointerToMember;
    /* [expr.unary.op]/4: only a qualified name forms a pointer to member */
    if (!is_scope_operator_before(argument.overload_name)) {
        member_class = {};
        member = false;
    }
    OwnedArray<TemplateArgument> success;
    OwnedArray<bool> success_set;
    uint32_t count = 0;
    /* [over.over]/3 (a pointer to member function): the member's
       cv-qualifier-seq is kept in the entity, so the target is compared
       without the one it has */
    QualifiedType compared = ft;
    Qualifiers wanted_cv = cv_none;
    if (member) {
        const struct Type &tf = type_table[ft.unqualified()];
        if (tf.function_ref != RefQualifier::None)
            return not_supported_because(
                at, "temp.deduct.call",
                "an overload set argument for a ref-qualified member function "
                "pointer");
        wanted_cv = tf.function_cv;
        compared = QualifiedType::make(
            type_table.function_qualified(ft.unqualified(), cv_none,
                                          RefQualifier::None),
            ft.cv());
    }
    for (sema::Function f : members.functions) {
        if (entity_table[f].nonstatic_member != member)
            continue;
        if (member &&
            (entity_table[f].member_cv & (cv_const | cv_volatile)) != wanted_cv)
            continue;
        OwnedArray<TemplateArgument> trial;
        OwnedArray<bool> trial_set;
        copy_deduction(values, set, trial, trial_set);
        uint32_t unknowns = deduction_unknowns;
        /* a pointer to member deduces its class too (children_t T::* from
           &While::children: T is While, [expr.unary.op]/3) */
        QualifiedType parameter_type = compared;
        QualifiedType argument_type = entity_table[f].type;
        if (member &&
            type_table[referred.unqualified()].kind ==
                Type::Kind::PointerToMember &&
            entity_table[entity_table[f].enclosing].kind ==
                Entity::Kind::ClassType) {
            parameter_type =
                QualifiedType::make(referred.unqualified(), cv_none);
            QualifiedType pointee = entity_table[f].type;
            if (entity_table[f].member_cv ||
                entity_table[f].member_ref != RefQualifier::None)
                pointee = QualifiedType::make(
                    type_table.function_qualified(pointee.unqualified(),
                                                  entity_table[f].member_cv,
                                                  entity_table[f].member_ref),
                    cv_none);
            argument_type =
                QualifiedType::make(type_table.pointer_to_member(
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
        return AnalysisResult::WellFormed;
    }
    if (count == 1)
        copy_deduction(success, success_set, values, set);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
