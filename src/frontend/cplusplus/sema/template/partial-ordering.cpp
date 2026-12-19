/*
 * partial-ordering.cpp: [temp.func.order] Partial ordering of function
 * templates, with [temp.deduct.partial] Deducing template arguments during
 * partial ordering and [temp.class.order] Partial ordering of class template
 * specializations.
 *
 * [temp.func.order]/3: "To produce the transformed template, for each type,
 * non-type, or template template parameter (including template parameter
 * packs ([temp.variadic]) thereof) synthesize a unique type, value, or class
 * template respectively and substitute it for each occurrence of that
 * parameter in the function type of the template."  A template's own
 * template_parameter types are such unique types to any other template:
 * deduce_type deduces the other's parameters from them and matches them
 * with nothing else.  Templates with non-type parameters, and types
 * deduce_type has no rules for (a template-id, a dependent name, a pointer
 * to member), are not ordered (unknown).
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "common/span.h"

namespace cplusplus
{

namespace
{

bool is_reference(const Types &table, QualifiedType t)
{
    Type::Kind k = table[t.unqualified()].kind;
    return k == Type::Kind::LvalueReference || k == Type::Kind::RvalueReference;
}

/* [temp.deduct.partial]/5: "If P is a reference type, P is replaced by the
   type referred to"; /7: "Remove any top-level cv-qualifiers" (the cv the
   referred type had kept for /6) */
QualifiedType transformed(const Types &table, QualifiedType t,
                          Qualifiers &referred_cv)
{
    if (is_reference(table, t))
        t = table[t.unqualified()].operand;
    referred_cv = t.cv();
    return QualifiedType::make(t.unqualified(), cv_none);
}

/* (a more cv-qualified than b) */
bool more_cv(Qualifiers a, Qualifiers b)
{
    return !b.without(a) && a != b;
}

} // namespace

/* typename X<T>::type, or a reference to one: as a parameter's type a
   non-deduced context ([temp.deduct.type]/5.1), as an argument's a unique
   type */
/* whether t, or a type it is made of by a pointer, reference, array or
   function, is a member of an unknown specialization */
bool SemanticAnalysis::names_unknown_specialization(QualifiedType t) const
{
    if (member_of_unknown_specialization(t))
        return true;
    const struct Type &x = type_table[t.unqualified()];
    switch (x.kind) {
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::Array:
    case Type::Kind::PointerToMember:
        return names_unknown_specialization(x.operand);
    case Type::Kind::Function:
        if (names_unknown_specialization(x.operand))
            return true;
        for (QualifiedType p : type_table.parameters(t.unqualified()))
            if (names_unknown_specialization(p))
                return true;
        return false;
    default:
        return false;
    }
}

bool SemanticAnalysis::member_of_unknown_specialization(QualifiedType t) const
{
    if (is_reference(type_table, t))
        t = type_table[t.unqualified()].operand;
    const struct Type &r = type_table[t.unqualified()];
    return r.kind == Type::Kind::Dependent &&
           entity_table[r.entity].kind == Entity::Kind::DependentMember;
}

/* [temp.deduct.type]/5.1 and /5.2: Q::name and decltype(expression),
   dependent: nothing is deduced from them */
bool SemanticAnalysis::non_deduced(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind != Type::Kind::Dependent)
        return false;
    const Entity &x = entity_table[r.entity];
    if (x.kind == Entity::Kind::DependentMember)
        return true;
    return x.kind == Entity::Kind::DependentWritten &&
           SyntaxRef(NodeIndex(static_cast<uint32_t>(x.value)))
               .is(SyntaxKind::DecltypeSpecifier);
}

/* [temp.deduct.type]/5: a pointer whose pointee is a non-deduced context */
bool SemanticAnalysis::pointer_to_non_deduced(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    return r.kind == Type::Kind::Pointer && non_deduced(r.operand);
}

/* [temp.deduct.partial]/12: whether type t may name template tt (a
   template template parameter), as a specialization's template or as a
   template argument; true where this does not look inside */
bool SemanticAnalysis::may_name_template(QualifiedType t,
                                         sema::TemplateName tt) const
{
    const struct Type &r = type_table[t.unqualified()];
    switch (r.kind) {
    case Type::Kind::Fundamental:
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration:
    case Type::Kind::TemplateParameter:
        return false;
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::PackExpansion:
        return may_name_template(r.operand, tt);
    case Type::Kind::Dependent:
        break;
    default:
        return true;
    }
    if (entity_table[r.entity].kind == Entity::Kind::DependentMember ||
        !entity_table[r.entity].instantiation ||
        specialized_template(r.entity) == tt)
        return true;
    for (uint32_t i = 0;
         i < specialization_argument_count(declared_of(r.entity)); i++) {
        const TemplateArgument &a =
            specialization_template_argument(declared_of(r.entity), i);
        if (a.kind != TemplateArgument::KindT::Type ||
            may_name_template(a.type, tt))
            return true;
    }
    return false;
}

/* a type partial ordering compares with deduce_type's rules alone */
bool SemanticAnalysis::orderable(QualifiedType t, bool packs,
                                 Optional<bool &> pack_argument,
                                 Optional<unsigned &> value_kinds) const
{
    const struct Type &r = type_table[t.unqualified()];
    switch (r.kind) {
    case Type::Kind::Dependent:
        /* [temp.deduct.type]/8's TT<T>: a class template's specialization
           in the template's own parameters, which deduce_type compares
           argument by argument against the other's (type arguments only: a
           non-type or pack argument is not compared by deduce_type here) */
        if (entity_table[r.entity].kind == Entity::Kind::DependentMember)
            return false;
        if (!entity_table[r.entity].instantiation)
            return false;
        for (uint32_t i = 0;
             i < specialization_argument_count(declared_of(r.entity)); i++) {
            const TemplateArgument &x =
                specialization_template_argument(declared_of(r.entity), i);
            /* a non-type argument that is a value or a non-type parameter
               (deduce_type's TT<i>), not an expression naming parameters
               (a non-deduced context, [temp.deduct.type]/5.3) */
            auto comparable = [&](const TemplateArgument &y) {
                /* (a member of a dependent specialization among the
                   arguments, Bar<X, typename enable_if<check<X>()>::type>:
                   a non-deduced context that must still match the other's
                   argument once substituted, which clang finds it does
                   not (CWG2160's check), not followed) */
                if (y.kind == TemplateArgument::KindT::Type &&
                    type_table[y.type.unqualified()].kind ==
                        Type::Kind::Dependent &&
                    entity_table[type_table[y.type.unqualified()].entity]
                            .kind == Entity::Kind::DependentMember)
                    return false;
                /* (a template: deduced or compared by its name) */
                if (y.kind == TemplateArgument::KindT::Type ||
                    y.kind == TemplateArgument::KindT::TemplateName)
                    return true;
                if (y.kind != TemplateArgument::KindT::Value)
                    return false;
                if (!y.template_entity)
                    return true;
                const Entity &parameter = entity_table[y.template_entity];
                /* [temp.deduct.type]/5.3: an expression naming parameters
                   is a non-deduced context, which deduce_type skips
                   (libc++'s swap(__bit_reference<_Cp>, ...) of
                   __bit_reference<_Cp, _Cp::__is_const>) */
                if (parameter.kind == Entity::Kind::DependentValue)
                    return true;
                /* (a parameter of placeholder type is ordered by that type
                   too ([temp.deduct.partial]): nothing separates two plain
                   auto ones, and the caller refuses auto against another
                   type; decltype(auto) and a constraint are not ordered) */
                bool decltype_auto = false;
                uint32_t named_concept = 0;
                bool placeholder = contains_placeholder(
                    parameter.type, decltype_auto, named_concept);
                if (placeholder &&
                    (!value_kinds || decltype_auto || named_concept))
                    return false;
                if (value_kinds) {
                    if (placeholder)
                        value_kinds.value() |= 1;
                    else
                        value_kinds.value() |= 2;
                }
                return true;
            };
            if (x.kind != TemplateArgument::KindT::Pack) {
                if (!comparable(x))
                    return false;
                continue;
            }
            /* a pack of arguments, S<I...>: each element the same, or
               the expansion of a parameter pack.  A pure pack expansion
               S<Ts...> has no fixed elements for CWG1432 to separate from
               another S<Us...>. */
            bool pure_expansion =
                x.count == 1 &&
                pack_arguments[x.value].kind == TemplateArgument::KindT::Pack &&
                pack_arguments[x.value].template_entity;
            if (pack_argument && !pure_expansion)
                pack_argument.value() = true;
            for (const TemplateArgument &y :
                 pack_arguments.run(x.value, x.count)) {
                bool expansion = y.kind == TemplateArgument::KindT::Pack &&
                                 y.template_entity;
                if (!expansion && !comparable(y))
                    return false;
            }
        }
        return true;
    case Type::Kind::TemplateParameter:
    case Type::Kind::Fundamental:
    case Type::Kind::Enumeration:
    case Type::Kind::ClassType:
        return true;
    case Type::Kind::PackExpansion:
        return packs && orderable(r.operand, packs, pack_argument, value_kinds);
    case Type::Kind::PointerToMember:
        if (!r.entity &&
            !orderable(QualifiedType::make(type_index_in(r.bound), cv_none),
                       packs, pack_argument, value_kinds))
            return false;
        return orderable(r.operand, packs, pack_argument, value_kinds);
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        return orderable(r.operand, packs, pack_argument, value_kinds);
    case Type::Kind::Array:
        return (r.bound_known || r.entity) &&
               orderable(r.operand, packs, pack_argument, value_kinds);
    case Type::Kind::Function: {
        if (!orderable(r.operand, packs, pack_argument, value_kinds))
            return false;
        CheckedSpan<const QualifiedType> list =
            type_table.parameters(t.unqualified());
        /* [temp.deduct.type]/10: a trailing function parameter pack is
           deduced element by element */
        for (uint32_t i = 0; i < r.parameter_count; i++)
            if (!orderable(list[i], packs || i + 1 == r.parameter_count,
                           pack_argument, value_kinds))
                return false;
        return true;
    }
    default:
        return false;
    }
}

/*
 * [temp.deduct.partial]/10: "Function template F is at least as
 * specialized as function template G if, for each pair of types used to
 * determine the ordering, the type from F is at least as specialized as
 * the type from G."  /3.1: "In the context of a function call, the types
 * used are those function parameter types for which the function call has
 * arguments": per argument, the parameter's type or the pattern of the
 * function parameter pack it falls in.  G's parameters are deduced from
 * F's transformed types (/2), together, so that one parameter of G has one
 * value.
 */
bool SemanticAnalysis::at_least_as_specialized(TemplateRef f, TemplateRef g,
                                               size_t arguments, bool &unknown,
                                               OrderingDeduction &found,
                                               bool f_reversed, bool g_reversed,
                                               bool f_object, bool g_object)
{
    OrderingScope deducing(ordering, found);
    const FunctionTemplate ff = function_templates[f];
    const FunctionTemplate gg = function_templates[g];
    QualifiedType ftype = entity_table[ff.entity].type;
    QualifiedType gtype = entity_table[gg.entity].type;
    struct Type fr = type_table[ftype.unqualified()];
    struct Type gr = type_table[gtype.unqualified()];
    CheckedSpan<const QualifiedType> fp =
        type_table.parameters(ftype.unqualified());
    CheckedSpan<const QualifiedType> gp =
        type_table.parameters(gtype.unqualified());
    /* [temp.func.order]/3: "If only one of the templates was originally a
       non-static member M of class X, a new first parameter is inserted in
       its function parameter list" */
    OwnedArray<QualifiedType> fwith, gwith;
    if (f_object) {
        with_object_parameter(f, fp, gp, fwith);
        fp = CheckedSpan<const QualifiedType>(fwith.data(), fwith.size());
        fr.parameter_count++;
    }
    if (g_object) {
        with_object_parameter(g, gp, fp, gwith);
        gp = CheckedSpan<const QualifiedType>(gwith.data(), gwith.size());
        gr.parameter_count++;
    }
    /* [temp.func.order]/3 (CWG2445): a synthesized candidate of reversed
       order takes its template's two parameters in the other order */
    if ((f_reversed && (fr.parameter_count != 2 || arguments != 2)) ||
        (g_reversed && (gr.parameter_count != 2 || arguments != 2))) {
        unknown = true;
        return false;
    }
    auto fparam = [&](size_t k) {
        if (f_reversed)
            k = 1 - k;
        return fp[k];
    };
    auto gparam = [&](size_t k) {
        if (g_reversed)
            k = 1 - k;
        return gp[k];
    };
    uint32_t ffixed = fr.parameter_count, gfixed = gr.parameter_count;
    if (ffixed && type_table[fp[ffixed - 1].unqualified()].kind ==
                      Type::Kind::PackExpansion)
        ffixed--;
    if (gfixed && type_table[gp[gfixed - 1].unqualified()].kind ==
                      Type::Kind::PackExpansion)
        gfixed--;
    /* [temp.deduct.partial]/3.1: only the parameter types "for which the
       function call has arguments" are used: the parameters after them,
       which have default arguments, take no part */
    if (arguments < ffixed)
        ffixed = static_cast<uint32_t>(arguments);
    if (arguments < gfixed)
        gfixed = static_cast<uint32_t>(arguments);
    if ((ffixed == fr.parameter_count && arguments != ffixed) ||
        (gfixed == gr.parameter_count && arguments != gfixed)) {
        unknown = true;
        return false;
    }
    /* a function parameter pack before the last parameter: not analysed */
    for (uint32_t i = 0; i + 1 < ffixed; i++)
        if (type_table[fp[i].unqualified()].kind == Type::Kind::PackExpansion) {
            unknown = true;
            return false;
        }
    for (uint32_t i = 0; i + 1 < gfixed; i++)
        if (type_table[gp[i].unqualified()].kind == Type::Kind::PackExpansion) {
            unknown = true;
            return false;
        }
    /* the template parameter pack G's function parameter pack expands
       (defaulted parameters may follow it: template <class... U, int = 0>) */
    uint32_t pack = gg.parameter_count;
    for (uint32_t i = 0; i < gg.parameter_count; i++)
        if (template_parameter_is_pack(gg.first_parameter + i))
            pack = i;
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < gg.parameter_count; i++) {
        values.append(TemplateArgument());
        set.append(false);
    }
    bool deduced = true;
    bool penalty = false;
    bool skipped = false;
    for (size_t k = 0; k < arguments; k++) {
        bool apack = k >= ffixed, ppack = k >= gfixed;
        /* (the arguments past the fixed parameters are the pack's) */
        QualifiedType a, p;
        if (apack)
            a = type_table[fp[ffixed].unqualified()].operand;
        else
            a = fparam(k);
        if (ppack)
            p = type_table[gp[gfixed].unqualified()].operand;
        else
            p = gparam(k);
        /* [temp.deduct.type]/10: "During partial ordering
           ([temp.deduct.partial]), if Ai was originally a function
           parameter pack: ... if Pi is not a function parameter pack,
           template argument deduction fails." */
        if (apack && !ppack)
            return false;
        /* [temp.deduct.type]/5.1: nothing is deduced from this pair */
        if (member_of_unknown_specialization(p)) {
            skipped = true;
            continue;
        }
        bool references =
            is_reference(type_table, a) && is_reference(type_table, p);
        bool a_lvalue =
            type_table[a.unqualified()].kind == Type::Kind::LvalueReference;
        bool p_lvalue =
            type_table[p.unqualified()].kind == Type::Kind::LvalueReference;
        Qualifiers acv = cv_none, pcv = cv_none;
        QualifiedType at = transformed(type_table, a, acv);
        QualifiedType pt = transformed(type_table, p, pcv);
        if (references) {
            /* [temp.deduct.partial]/9: "If, for a given type, the types
               are identical after the transformations above and both P and
               A were reference types (before being replaced with the type
               referred to above): if the type from the argument template
               was an lvalue reference and the type from the parameter
               template was not, the parameter type is not considered to be
               at least as specialized as the argument type; otherwise, if
               the type from the argument template is more cv-qualified
               than the type from the parameter template (as described
               above), the parameter type is not considered to be at least
               as specialized as the argument type."  For F's type to be
               at least as specialized as G's, G's is the argument here */
            OwnedArray<TemplateArgument> v1, v2;
            OwnedArray<bool> s1, s2;
            for (uint32_t i = 0; i < gg.parameter_count; i++) {
                v1.append(TemplateArgument());
                s1.append(false);
            }
            for (uint32_t i = 0; i < ff.parameter_count; i++) {
                v2.append(TemplateArgument());
                s2.append(false);
            }
            OrderingDeduction both;
            bool identical = false;
            {
                OrderingScope comparing(ordering, both);
                identical = deduce_type(pt, at, v1, s1, true) &&
                            deduce_type(at, pt, v2, s2, true);
            }
            if (identical && !both.ignored_expansion) {
                if (p_lvalue && !a_lvalue)
                    penalty = true;
                else if (more_cv(pcv, acv))
                    penalty = true;
            }
        }
        /* [temp.deduct.type]/4: a non-deduced context deduces nothing,
           and takes no part in whether deduction succeeds */
        if (non_deduced(pt))
            continue;
        /* (a pointer to one: the pointer is all there is to match,
           abseil's type_identity<T>::type *) */
        if (pointer_to_non_deduced(pt)) {
            if (type_table[at.unqualified()].kind != Type::Kind::Pointer)
                deduced = false;
            continue;
        }
        if (!ppack) {
            if (!deduce_type(pt, at, values, set, true))
                deduced = false;
            continue;
        }
        /* /8: "If P is a function parameter pack, the type A of each
           remaining parameter type of the argument template is compared
           with the type P of the declarator-id of the function parameter
           pack.  Each comparison deduces template arguments for subsequent
           positions in the template parameter packs expanded by the
           function parameter pack." */
        OwnedArray<TemplateArgument> one;
        OwnedArray<bool> one_set;
        for (uint32_t i = 0; i < values.size(); i++) {
            one.append(values[i]);
            one_set.append(set[i] && i != pack);
        }
        if (!deduce_type(pt, at, one, one_set, true)) {
            deduced = false;
            continue;
        }
        for (uint32_t i = 0; i < values.size(); i++)
            if (i != pack && one_set[i] && !set[i]) {
                values[i] = one[i];
                set[i] = true;
            }
    }
    /* [temp.deduct.partial]/12: a parameter that only a skipped pair
       uses may be left without a value; whether one does is not looked
       into, so every type parameter needs one from the other pairs */
    for (uint32_t i = 0; skipped && deduced && i < gg.parameter_count; i++) {
        TemplateParameterParts form;
        if (!set[i] &&
            (!template_parameter_form(
                 template_parameter_nodes[gg.first_parameter + i], form) ||
             form.type))
            unknown = true;
    }
    return deduced && !penalty;
}

/* [temp.deduct.partial]/3.3: "In other contexts the function template's
   function type is used": whether G's parameters are deduced from F's
   transformed function type (/2) */
bool SemanticAnalysis::function_type_at_least_as_specialized(
    TemplateRef f, TemplateRef g, OrderingDeduction &found)
{
    OrderingScope deducing(ordering, found);
    const FunctionTemplate &ff = function_templates[f];
    const FunctionTemplate &gg = function_templates[g];
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < gg.parameter_count; i++) {
        values.append(TemplateArgument());
        set.append(false);
    }
    /* [temp.deduct.type]/8: a value-dependent noexcept-specifier
       (noexcept(noexcept(T()))) deduces nothing and is no type to compare
       with the other's (template<class T, class U> f(U)
       noexcept(noexcept(T())) against template<class T> f(T*) noexcept) */
    ScopedValue<bool> dependent_noexcept(
        ordering_dependent_noexcept,
        entity_table[ff.entity].exceptions.allows ==
                ExceptionSpecification::Allowance::Unknown ||
            entity_table[gg.entity].exceptions.allows ==
                ExceptionSpecification::Allowance::Unknown);
    return deduce_type(entity_table[gg.entity].type,
                       entity_table[ff.entity].type, values, set, true);
}

/*
 * [temp.deduct.partial]/3.2: "In the context of a call to a conversion
 * function, the return types of the conversion function templates are
 * used."  Of the templates t1 and t2 (entities), 1 when t1 is more
 * specialized (t2's return type is deduced from t1's and not the other way
 * round), -1 when t2 is, 0 when neither.  The return types are transformed
 * as call ordering's parameter types are: /5 "If P is a reference type, P
 * is replaced by the type referred to", /7 "Remove any top-level
 * cv-qualifiers", and /9 for two references identical after that.
 */
int SemanticAnalysis::conversion_template_order(sema::TemplateName t1,
                                                sema::TemplateName t2)
{
    const FunctionTemplate ft1 =
        function_templates[entity_table[t1].template_record];
    const FunctionTemplate ft2 =
        function_templates[entity_table[t2].template_record];
    QualifiedType o1 = signature(t1).result();
    QualifiedType o2 = signature(t2).result();
    Qualifiers cv1 = cv_none, cv2 = cv_none;
    QualifiedType r1 = transformed(type_table, o1, cv1);
    QualifiedType r2 = transformed(type_table, o2, cv2);
    OrderingDeduction found;
    OrderingScope deducing(ordering, found);
    OwnedArray<TemplateArgument> v1, v2;
    OwnedArray<bool> s1, s2;
    for (uint32_t i = 0; i < ft1.parameter_count; i++) {
        v1.append(TemplateArgument());
        s1.append(false);
    }
    for (uint32_t i = 0; i < ft2.parameter_count; i++) {
        v2.append(TemplateArgument());
        s2.append(false);
    }
    bool two_from_one = deduce_type(r2, r1, v2, s2, true);
    bool one_from_two = deduce_type(r1, r2, v1, s1, true);
    if (two_from_one && one_from_two && is_reference(type_table, o1) &&
        is_reference(type_table, o2)) {
        /* /9: "if the type from the argument template was an lvalue
           reference and the type from the parameter template was not, the
           parameter type is not considered to be at least as specialized as
           the argument type; otherwise, if the type from the argument
           template is more cv-qualified than the type from the parameter
           template ..., the parameter type is not considered to be at least
           as specialized as the argument type" */
        bool l1 =
            type_table[o1.unqualified()].kind == Type::Kind::LvalueReference;
        bool l2 =
            type_table[o2.unqualified()].kind == Type::Kind::LvalueReference;
        if (l1 != l2) {
            /* the lvalue reference is the more specialized */
            two_from_one = l1;
            one_from_two = l2;
        } else if (more_cv(cv1, cv2) || more_cv(cv2, cv1)) {
            /* the more cv-qualified is the more specialized */
            two_from_one = more_cv(cv1, cv2);
            one_from_two = more_cv(cv2, cv1);
        }
    }
    if (two_from_one && !one_from_two)
        return 1;
    if (one_from_two && !two_from_one)
        return -1;
    return 0;
}

/* whether function template t's parameter i is a template parameter, by
   value or by reference */
bool SemanticAnalysis::template_parameter_alone(TemplateRef t, uint32_t i) const
{
    QualifiedType type = entity_table[function_templates[t].entity].type;
    const struct Type &r = type_table[type.unqualified()];
    if (r.kind != Type::Kind::Function || i >= r.parameter_count)
        return false;
    Qualifiers cv = cv_none;
    QualifiedType p = transformed(
        type_table, type_table.parameters(type.unqualified())[i], cv);
    return type_table[p.unqualified()].kind == Type::Kind::TemplateParameter;
}

/* whether t's function parameter i is, after
   [temp.deduct.partial]/5-/7, a template specialization named with
   dependent arguments */
bool SemanticAnalysis::template_specialization_parameter(TemplateRef t,
                                                         uint32_t i) const
{
    QualifiedType type = entity_table[function_templates[t].entity].type;
    const struct Type &r = type_table[type.unqualified()];
    if (r.kind != Type::Kind::Function || i >= r.parameter_count)
        return false;
    Qualifiers cv = cv_none;
    QualifiedType p = transformed(
        type_table, type_table.parameters(type.unqualified())[i], cv);
    const struct Type &q = type_table[p.unqualified()];
    if (q.kind != Type::Kind::Dependent)
        return false;
    const Entity &e = entity_table[q.entity];
    return e.kind != Entity::Kind::DependentMember &&
           static_cast<bool>(e.instantiation);
}

/*
 * [temp.func.order]/3: the parameter inserted first for a member template
 * M of class X ordered against a non-member: "Given cv as the
 * cv-qualifiers of M (if any), the new parameter is of type "rvalue
 * reference to cv X" if the optional ref-qualifier of M is && or if M has
 * no ref-qualifier and the first parameter of the other template has
 * rvalue reference type.  Otherwise, the new parameter is of type "lvalue
 * reference to cv X"."  out is t's parameters (own) after it.
 */
void SemanticAnalysis::with_object_parameter(
    TemplateRef t, CheckedSpan<const QualifiedType> own,
    CheckedSpan<const QualifiedType> other, OwnedArray<QualifiedType> &out)
{
    const Entity &m = entity_table[function_templates[t].entity];
    QualifiedType x = QualifiedType::make(
        entity_table[m.enclosing].type.unqualified(), object_cv(m.member_cv));
    bool rvalue = m.member_ref == RefQualifier::Rvalue;
    if (m.member_ref == RefQualifier::None && !other.empty() &&
        type_table[other[0].unqualified()].kind == Type::Kind::RvalueReference)
        rvalue = true;
    TypeIndex object = type_table.lvalue_reference_to(x);
    if (rvalue)
        object = type_table.rvalue_reference_to(x);
    out.append(QualifiedType::make(object, cv_none));
    for (auto i : own)
        out.append(i);
}

int SemanticAnalysis::function_template_order(TemplateRef f, TemplateRef g,
                                              size_t arguments, bool &unknown,
                                              bool f_reversed, bool g_reversed,
                                              OrderingContext context,
                                              bool f_object, bool g_object)
{
    bool whole_type = context == OrderingContext::FunctionType;
    unknown = false;
    /* a non-type pack parameter or a specialization with a pack of
       arguments took part */
    bool packs_taken = false;
    /* the kinds of non-type parameter in the types: plain auto 1, other 2 */
    unsigned value_kinds = 0;
    std::array<const TemplateRef, 2> both = {f, g};
    for (TemplateRef x : both) {
        const FunctionTemplate t = function_templates[x];
        /* [temp.deduct.partial]/12: a parameter no function parameter's
           type uses takes no part; where none of the types depends on a
           parameter (a constructor of a class specialization, templated by
           its defaulted parameters alone: tuple(const T&...)), a template
           template parameter or a non-type pack is no obstacle */
        bool dependent_types = false;
        QualifiedType declared = entity_table[t.entity].type;
        const struct Type d = type_table[declared.unqualified()];
        CheckedSpan<const QualifiedType> types_of =
            type_table.parameters(declared.unqualified());
        for (uint32_t i = 0; i < d.parameter_count; i++)
            if (depends_on_template_parameter(types_of[i]))
                dependent_types = true;
        if (whole_type && depends_on_template_parameter(d.operand))
            dependent_types = true;
        for (auto [i, parameter_node] : enumerate(template_parameter_nodes.run(
                 t.first_parameter, t.parameter_count))) {
            /* (a type-parameter, or an invented one, [dcl.fct]/22; a
               non-type parameter takes no part: [temp.deduct.partial]/12,
               "a template parameter may remain without a value provided
               it is not used in the types being used for partial
               ordering", and a use in a parameter type is a type orderable
               refuses) */
            TemplateParameterParts form;
            bool template_used = false;
            if (!template_parameter_form(parameter_node, form))
                unknown = true;
            else if (dependent_types && form.template_template) {
                Optional<sema::Declared> pe = template_parameters_of(t)[i];
                /* [temp.deduct.type]/8: TT<A> is compared with the other's
                   parameter where that is a template parameter alone or
                   itself a specialization */
                TemplateRef other = f;
                if (x == f)
                    other = g;
                for (uint32_t k = 0; k < d.parameter_count; k++)
                    if (may_name_template(types_of[k],
                                          template_name_of(index_of(pe))) &&
                        (f_reversed || g_reversed ||
                         (!template_parameter_alone(other, k) &&
                          !template_specialization_parameter(other, k))))
                        template_used = true;
                /* (a return type that is a non-deduced context,
                   HT<String>::MaybeType, deduces nothing: its use of TT
                   takes no part, [temp.deduct.type]/5.1) */
                if (whole_type && !non_deduced(d.operand) &&
                    !member_of_unknown_specialization(d.operand))
                    template_used =
                        template_used ||
                        may_name_template(d.operand,
                                          template_name_of(index_of(pe)));
                if (template_used)
                    unknown = true;
            } else if (dependent_types && !form.type && form.pack)
                packs_taken = true;
        }
        QualifiedType type = entity_table[t.entity].type;
        const struct Type r = type_table[type.unqualified()];
        CheckedSpan<const QualifiedType> list =
            type_table.parameters(type.unqualified());
        /* [temp.deduct.partial]/3.1: the types used are those of
           parameters the call has arguments for, so a C ellipsis no
           argument reaches takes no part */
        if (r.kind != Type::Kind::Function ||
            (r.variadic && (whole_type || arguments > r.parameter_count)))
            unknown = true;
        if (whole_type && !unknown && !non_deduced(r.operand) &&
            !member_of_unknown_specialization(r.operand) &&
            !orderable(r.operand, false, packs_taken, value_kinds))
            unknown = true;
        for (uint32_t i = 0; i < r.parameter_count && !unknown; i++)
            /* (a non-deduced parameter itself: at_least_as_specialized
               compares nothing with it as P) */
            if (!non_deduced(list[i]) &&
                !member_of_unknown_specialization(list[i]) &&
                !pointer_to_non_deduced(list[i]) &&
                !orderable(list[i], true, packs_taken, value_kinds)) {
                /* (a class template's specialization with an expression
                   among its arguments, Vec128<T, 8 / sizeof(T)>: where
                   the other's parameter is a template parameter alone, it
                   is deduced from anything, and nothing of this one is
                   deduced from that parameter's unique type) */
                TemplateRef other = f;
                if (x == f)
                    other = g;
                if (f_reversed || g_reversed ||
                    !template_parameter_alone(other, i))
                    unknown = true;
            }
    }
    if (unknown || value_kinds == 3) {
        unknown = true;
        return 0;
    }
    bool fg = false, gf = false;
    OrderingDeduction from_f, from_g;
    if (whole_type) {
        fg = function_type_at_least_as_specialized(f, g, from_f);
        gf = function_type_at_least_as_specialized(g, f, from_g);
    } else {
        fg =
            at_least_as_specialized(f, g, arguments, unknown, from_f,
                                    f_reversed, g_reversed, f_object, g_object);
        gf =
            at_least_as_specialized(g, f, arguments, unknown, from_g,
                                    g_reversed, f_reversed, g_object, f_object);
    }
    /* [ext:clang_trailing_pack_ordering] both deductions succeed, one of
       them only by ignoring a pack expansion */
    bool one_ignored =
        fg && gf && from_f.ignored_expansion != from_g.ignored_expansion;
    /* (a tie with packs of arguments is not claimed:
       [temp.deduct.type]/9's ignored pack expansion leaves clang to order
       such templates by CWG1432, which is open) */
    if (packs_taken && fg == gf && !one_ignored)
        unknown = true;
    if (unknown)
        return 0;
    if (fg && !gf)
        return 1;
    if (gf && !fg)
        return -1;
    if (!fg)
        return 0;
    /* [temp.deduct.partial]/11: "If, after considering the above, function
       template F is at least as specialized as function template G and
       vice-versa, and if G has a trailing function parameter pack for which
       F does not have a corresponding parameter, and if F does not have a
       trailing function parameter pack, then F is more specialized than
       G." */
    auto trailing_pack = [&](TemplateRef x, uint32_t &position) {
        QualifiedType type = entity_table[function_templates[x].entity].type;
        const struct Type r = type_table[type.unqualified()];
        CheckedSpan<const QualifiedType> list =
            type_table.parameters(type.unqualified());
        position = r.parameter_count;
        if (!r.parameter_count ||
            type_table[list[r.parameter_count - 1].unqualified()].kind !=
                Type::Kind::PackExpansion)
            return false;
        position = r.parameter_count - 1;
        return true;
    };
    uint32_t fcount = 0, gcount = 0;
    bool fpack = trailing_pack(f, fcount), gpack = trailing_pack(g, gcount);
    fcount += static_cast<uint32_t>(f_object);
    gcount += static_cast<uint32_t>(g_object);
    if (gpack && !fpack && fcount <= gcount)
        return 1;
    if (fpack && !gpack && gcount <= fcount)
        return -1;
    /* [ext:clang_trailing_pack_ordering] the template whose pack the other
       had nothing for is the less specialized */
    if (one_ignored) {
        if (from_f.ignored_expansion)
            return -1;
        return 1;
    }
    /* [temp.func.order]/6.2.2: else, with equivalent template-parameter-lists
       and function parameters, "if one is more constrained than the other
       ([temp.constr.order]), the more constrained template is more
       specialized": here a constrained template against one without
       constraints ([temp.constr.order]/1.2's subsumption of two sets of
       constraints is not analysed) */
    if (fcount != gcount || fpack != gpack ||
        function_templates[f].parameter_count !=
            function_templates[g].parameter_count)
        return 0;
    /* (the function parameters' types of the same form at least: T against
       const T & are not equivalent, PR53640) */
    {
        QualifiedType ft = entity_table[function_templates[f].entity].type;
        QualifiedType gt = entity_table[function_templates[g].entity].type;
        CheckedSpan<const QualifiedType> fl =
            type_table.parameters(ft.unqualified());
        CheckedSpan<const QualifiedType> gl =
            type_table.parameters(gt.unqualified());
        /* (a member against a non-member: the member's inserted object
           parameter stands first) */
        OwnedArray<QualifiedType> fwith, gwith;
        if (f_object) {
            with_object_parameter(f, fl, gl, fwith);
            fl = CheckedSpan<const QualifiedType>(fwith.data(), fwith.size());
        }
        if (g_object) {
            with_object_parameter(g, gl, fl, gwith);
            gl = CheckedSpan<const QualifiedType>(gwith.data(), gwith.size());
        }
        if (fl.size() != gl.size())
            return 0;
        for (size_t i = 0; i < fl.size(); i++)
            if (fl[i].cv() != gl[i].cv() ||
                type_table[fl[i].unqualified()].kind !=
                    type_table[gl[i].unqualified()].kind)
                return 0;
    }
    bool fc = ordering_constrained(f);
    bool gc = ordering_constrained(g);
    if (fc && gc)
        return constraint_subsumption_order(f, g);
    return static_cast<int>(fc) - static_cast<int>(gc);
}

/* whether the template f has associated constraints ([temp.constr.decl]),
   an implicit guide's its constructor's too */
bool SemanticAnalysis::ordering_constrained(TemplateRef f)
{
    const FunctionTemplate &ft = function_templates[f];
    /* ([temp.constr.decl]/3: the template-head's constraints and the
       trailing requires-clause's) */
    if (template_head_constrained(ft.declaration) ||
        trailing_constraint(ft.declaration))
        return true;
    if (!ft.implicit_guide || !ft.guide_constructor)
        return false;
    SyntaxElement constructor(ft.guide_constructor);
    if (constructor.is(SyntaxKind::TemplateDeclaration))
        return template_head_constrained(ft.guide_constructor) ||
               trailing_constraint(ft.guide_constructor);
    bool requires_clause = false;
    for (SyntaxElement c : constructor.elements())
        requires_clause = requires_clause || c.is(SyntaxKind::RequiresClause);
    return requires_clause;
}

/*
 * [temp.constr.order] of two function templates with equivalent
 * template-parameter-lists and parameter types, by the atomic constraints of
 * their associated constraints ([temp.constr.normal]: concepts expanded):
 * 1 where f's subsume g's and are not subsumed by them, -1 the reverse.
 */
int SemanticAnalysis::constraint_subsumption_order(TemplateRef f, TemplateRef g)
{
    OwnedArray<uint64_t> a, b;
    function_template_atoms(f, a);
    function_template_atoms(g, b);
    bool f_sub_g = atoms_subsume(a, b);
    bool g_sub_f = atoms_subsume(b, a);
    if (f_sub_g && !g_sub_f)
        return 1;
    if (g_sub_f && !f_sub_g)
        return -1;
    return 0;
}

/*
 * [temp.constr.order] of two non-template member functions f and g of one
 * class by their trailing requires-clauses ([over.match.best]/2.7): 1
 * where f's subsume g's and are not subsumed by them, -1 the reverse, 0
 * otherwise or when either clause is not known.  The clauses are the
 * pattern's, so a name of the enclosing template stands for the same
 * parameter in both and needs no mapping.
 */
int SemanticAnalysis::member_constraint_order(sema::Function f,
                                              sema::Function g)
{
    SyntaxElement cf(entity_table[f].details().trailing_constraint);
    SyntaxElement cg(entity_table[g].details().trailing_constraint);
    if (!cf || !cg || cf.size() != 2 || cg.size() != 2 ||
        entity_table[f].enclosing != entity_table[g].enclosing)
        return 0;
    OwnedArray<uint64_t> a, b;
    OwnedArray<ConstraintBinding> env;
    const sema::Scope scope = declaring_scope(f);
    disjunctions_expanded = 0;
    constraint_atoms_truncated = false;
    constraint_atoms(first_element(cf.elements(1)), scope, env, a, 0);
    constraint_atoms(first_element(cg.elements(1)), scope, env, b, 0);
    bool f_sub_g = atoms_subsume(a, b);
    bool g_sub_f = atoms_subsume(b, a);
    if (f_sub_g && !g_sub_f)
        return 1;
    if (g_sub_f && !f_sub_g)
        return -1;
    return 0;
}

/* specialization_atoms' atoms of function template f, then its trailing
   requires-clause's and, an implicit guide's, its constructor's
   ([temp.constr.decl]/3, [over.match.class.deduct]/1.1) */
void SemanticAnalysis::function_template_atoms(TemplateRef f,
                                               OwnedArray<uint64_t> &atoms)
{
    specialization_atoms(f.number(), atoms);
    const FunctionTemplate ft = function_templates[f];
    sema::Scope scope = declaring_scope(ft.entity);
    OwnedArray<ConstraintBinding> env;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        Optional<sema::Declared> p = template_parameters_of(ft)[i];
        env.append(
            ConstraintBinding{.name = entity_table[p].name, .value = i + 1});
    }
    auto add = [&](SyntaxElement constraint) {
        if (constraint)
            constraint_atoms(constraint, scope, env, atoms, 0);
    };
    add(trailing_constraint(ft.declaration));
    if (!ft.implicit_guide || !ft.guide_constructor)
        return;
    SyntaxElement constructor(ft.guide_constructor);
    if (constructor.is(SyntaxKind::TemplateDeclaration)) {
        SyntaxRef member = ft.guide_constructor;
        add(head_constraint(member));
        add(trailing_constraint(member));
        return;
    }
    for (SyntaxElement c : constructor.elements())
        if (c.is(SyntaxKind::RequiresClause) && c.size() == 2)
            add(last_element(c.elements()));
}

/* the scope the nested-name-specifier q nominates, from scope (its names
   looked up as members, through inline namespaces), scope if unknown */
sema::Scope SemanticAnalysis::constraint_qualifier(sema::Scope scope,
                                                   SyntaxElement q)
{
    Optional<sema::Scope> from = {};
    for (SyntaxElement x : q.elements()) {
        if (!x.is_identifier())
            continue;
        Optional<sema::Declared> named = {};
        if (from)
            named = lookup_qualified(scope_at(index_of(from)),
                                     tokens.identifier(x.token()),
                                     LookupFilter::Any)
                        .entity;
        else
            named = constraint_name(scope, x.token());
        if (!named)
            return scope;
        from = optional_scope(index_of(named));
    }
    if (!from)
        return scope;
    return from.value();
}

Optional<sema::Declared>
SemanticAnalysis::constraint_member_concept(sema::Scope scope, TokenIndex i)
{
    Optional<sema::Declared> e = constraint_concept(scope, i);
    if (!e)
        e = lookup_qualified(scope, tokens.identifier(i), LookupFilter::Any)
                .entity;
    /* declared in an inline namespace of scope ([namespace.def]/4) */
    if (!e || !concept_of(e))
        e = constraint_member(scope, i);
    if (e && concept_of(e))
        return e;
    return {};
}

void SemanticAnalysis::conjoin_atom(OwnedArray<uint64_t> &atoms, uint64_t atom)
{
    OwnedArray<uint64_t> out;
    for (uint64_t x : atoms) {
        if (x == clause_end)
            out.append(atom);
        out.append(x);
    }
    out.append(atom);
    atoms = static_cast<OwnedArray<uint64_t> &&>(out);
}

/* [temp.constr.order]: p subsumes q where each disjunctive clause of p
   holds all the atoms of some clause of q */
bool SemanticAnalysis::atoms_subsume(const OwnedArray<uint64_t> &p,
                                     const OwnedArray<uint64_t> &q) const
{
    size_t start = 0;
    for (size_t end = 0; end <= p.size(); end++) {
        if (end < p.size() && p[end] != clause_end)
            continue;
        bool some = false, all = true;
        for (size_t k = 0; k <= q.size() && !some; k++) {
            if (k == q.size() || q[k] == clause_end) {
                some = all;
                all = true;
                continue;
            }
            bool found = false;
            for (size_t i = start; i < end; i++)
                found |= p[i] == q[k] || fold_subsumes(p[i], q[k]);
            all &= found;
        }
        if (!some)
            return false;
        start = end + 1;
    }
    return true;
}

/* [temp.constr.order] (C++26): a fold expanded constraint subsumes
   another of the same fold operator whose pattern its own subsumes */
bool SemanticAnalysis::fold_subsumes(uint64_t p, uint64_t q) const
{
    for (const FoldAtom &a : fold_atoms) {
        if (a.atom != p)
            continue;
        for (const FoldAtom &b : fold_atoms) {
            if (b.atom != q || a.conjunction != b.conjunction)
                continue;
            OwnedArray<uint64_t> first, second;
            for (uint32_t i = 0; i < a.count; i++)
                first.append(fold_patterns[a.first + i]);
            for (uint32_t i = 0; i < b.count; i++)
                second.append(fold_patterns[b.first + i]);
            return atoms_subsume(first, second);
        }
    }
    return false;
}

/* [temp.constr.normal]/1.4 (C++26): a unary fold over && or || is one
   fold expanded constraint of its pattern's normal form */
bool SemanticAnalysis::fold_atom(SyntaxElement e, sema::Scope scope,
                                 const OwnedArray<ConstraintBinding> &env,
                                 OwnedArray<uint64_t> &atoms, unsigned depth)
{
    if (tokens.files.behavior.edition < StandardEdition::Cplusplus26 ||
        !e.is(SyntaxKind::FoldExpression) || e.size() != 5 || depth >= 32)
        return false;
    OwnedArray<SyntaxElement> parts;
    for (SyntaxElement x : e.elements())
        parts.append(x);
    /* ( E op ... ) or ( ... op E ) */
    const bool left = parts[1].is(PreprocessingOpOrPunc::Ellipsis);
    size_t written = 1;
    if (left)
        written = 3;
    const bool conjunction =
        parts[2].is(PreprocessingOpOrPunc::AmpersandAmpersand);
    if (!conjunction && !parts[2].is(PreprocessingOpOrPunc::BarBar))
        return false;
    OwnedArray<uint64_t> pattern;
    constraint_atoms(parts[written], scope_at(scope), env, pattern, depth + 1);
    uint64_t atom = 0x84222325cbf29ce4ull;
    if (conjunction)
        atom = 0x9ce484222325cbf2ull;
    for (uint64_t x : pattern)
        atom = (atom ^ x) * 0x100000001b3ull;
    fold_atoms.append(FoldAtom{.atom = atom,
                               .conjunction = conjunction,
                               .first = fold_patterns.size(),
                               .count = pattern.size()});
    for (uint64_t x : pattern)
        fold_patterns.append(x);
    conjoin_atom(atoms, atom);
    return true;
}

/*
 * [temp.constr.normal]: the atomic constraints of the normal form of the
 * constraint-expression e, added to atoms: conjunctions split, concept-ids
 * replaced by their definitions, with env the parameter mapping (each name
 * in scope and what it stands for).  An atomic constraint is its expression
 * and its mapping ([temp.constr.atomic]/2).  The atoms are kept in
 * disjunctive normal form (clause_end).
 */
void SemanticAnalysis::constraint_atoms(
    SyntaxElement e, sema::Scope scope,
    const OwnedArray<ConstraintBinding> &env, OwnedArray<uint64_t> &atoms,
    unsigned depth)
{
    while (
        e.is(SyntaxKind::PrimaryExpression) && e.size() == 3 &&
        first_element(e.elements()).is(PreprocessingOpOrPunc::LeftParenthesis))
        e = first_element(e.elements(1));
    if (e.is(SyntaxKind::LogicalAndExpression,
             SyntaxKind::ConstraintLogicalAndExpression) &&
        e.size() == 3) {
        constraint_atoms(first_element(e.elements()), scope, env, atoms, depth);
        constraint_atoms(last_element(e.elements()), scope, env, atoms, depth);
        return;
    }
    /* [temp.constr.normal]/1.1: a disjunction's clauses are those of either
       side (one atom, which can only miss a subsumption, when the form
       would grow large) */
    if (e.is(SyntaxKind::LogicalOrExpression,
             SyntaxKind::ConstraintLogicalOrExpression) &&
        e.size() == 3) {
        if (atoms.size() >= 1024 || disjunctions_expanded >= 4096) {
            constraint_atoms_truncated = true;
        } else {
            disjunctions_expanded++;
            OwnedArray<uint64_t> other;
            for (uint64_t x : atoms)
                other.append(x);
            constraint_atoms(first_element(e.elements()), scope, env, atoms,
                             depth);
            constraint_atoms(last_element(e.elements()), scope, env, other,
                             depth);
            atoms.append(clause_end);
            for (uint64_t x : other)
                atoms.append(x);
            return;
        }
    }
    if (fold_atom(e, scope, env, atoms, depth))
        return;
    SyntaxElement id = e;
    Optional<sema::Scope> from = optional_scope(scope);
    while (id.is_node() && !id.is(SyntaxKind::SimpleTemplateId) && id.size()) {
        SyntaxElement last = last_element(id.elements());
        if (id.size() == 2 &&
            first_element(id.elements()).is(SyntaxKind::NestedNameSpecifier)) {
            from = optional_scope(constraint_qualifier(
                scope_at(index_of(from)), first_element(id.elements())));
        } else if (id.size() != 1) {
            break;
        }
        id = last;
    }
    if (id.is(SyntaxKind::SimpleTemplateId) && id.size() >= 4 &&
        first_element(id.elements()).is_token() && depth < 32) {
        Optional<sema::Declared> named = constraint_member_concept(
            scope_at(index_of(from)), first_element(id.elements()).token());
        TemplateRef ct;
        if (named)
            ct = concept_of(named);
        if (ct) {
            OwnedArray<SyntaxElement> written;
            OwnedArray<bool> expansion;
            for (SyntaxElement x : id.elements())
                if (x.is(SyntaxKind::TemplateArgumentList))
                    expansion_list(x, written, expansion);
            if (written.empty())
                between_angles(id, written);
            OwnedArray<uint64_t> arguments;
            for (const SyntaxElement &a : written)
                arguments.append(concept_argument_mapping(a, env));
            concept_atoms(ct, arguments, atoms, depth + 1);
            return;
        }
    }
    /* [temp.constr.atomic]/2: identical only from the same appearance of
       the expression, a lone `true` too */
    TokenIndex at{};
    if (e.is_token())
        at = e.token();
    else
        at = e.first_token();
    uint64_t key = (static_cast<uint64_t>(at.index()) * 0x9e3779b97f4a7c15ull) ^
                   constraint_mapping(e, env);
    conjoin_atom(atoms, key);
}

/* the atoms of concept ct's definition with its parameters mapped to
   arguments ([temp.constr.normal]/1.4) */
void SemanticAnalysis::concept_atoms(TemplateRef ct,
                                     const OwnedArray<uint64_t> &arguments,
                                     OwnedArray<uint64_t> &atoms,
                                     unsigned depth)
{
    const FunctionTemplate c = function_templates[ct];
    OwnedArray<ConstraintBinding> env;
    for (uint32_t i = 0; i < c.parameter_count && i < arguments.size(); i++) {
        Optional<sema::Declared> p =
            template_parameter_entities[c.first_parameter + i];
        env.append(ConstraintBinding{.name = entity_table[p].name,
                                     .value = arguments[i]});
    }
    /* a reference argument for a parameter the definition forms a pointer
       to (T*): the substitution fails */
    for (uint32_t i = 0; i < c.parameter_count && i < arguments.size(); i++) {
        bool reference = false;
        for (uint64_t r : reference_arguments)
            reference |= r == arguments[i];
        if (!reference)
            continue;
        uint32_t name =
            entity_table[template_parameter_entities[c.first_parameter + i]]
                .name;
        SyntaxElement body = first_element(c.definition.elements(3));
        TokenIndex end = tree[body.index()].end_token;
        for (TokenIndex t = body.first_token(); t + 1 < end; t++)
            if (tokens[t].kind == TokenKind::Identifier &&
                tokens.identifier(t) == name &&
                tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
                tokens[t + 1].op_or_punc == PreprocessingOpOrPunc::Star)
                composite_concept_arguments++;
    }
    constraint_atoms(first_element(c.definition.elements(3)),
                     declaring_scope(c.entity), env, atoms, depth);
}

/* constraint_mapping of a concept's argument; a reference type is
   remembered: normalization substitutes it into the concept's definition,
   where it can fail (T& into T*, [temp.constr.normal]/1; concept_atoms) */
uint64_t SemanticAnalysis::concept_argument_mapping(
    SyntaxElement a, const OwnedArray<ConstraintBinding> &env)
{
    uint64_t mapped = constraint_mapping(a, env);
    if (a.is_node())
        for (TokenIndex t = a.first_token(); t < tree[a.index()].end_token; t++)
            if (tokens[t].kind == TokenKind::OperatorOrPunctuator &&
                (tokens[t].op_or_punc == PreprocessingOpOrPunc::Ampersand ||
                 tokens[t].op_or_punc ==
                     PreprocessingOpOrPunc::AmpersandAmpersand)) {
                reference_arguments.append(mapped);
                break;
            }
    return mapped;
}

/* whether e names nothing and has a literal: its value is the same wherever
   it is written */
bool SemanticAnalysis::only_literals(SyntaxElement e) const
{
    if (e.is(SyntaxKind::TypeId))
        return false;
    TokenIndex first = 0, end = 0;
    if (e.is_token()) {
        first = e.token();
        end = first + 1;
    } else {
        first = e.first_token();
        end = tree[e.index()].end_token;
    }
    bool literal = false;
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind == TokenKind::Identifier)
            return false;
        literal |= tokens[t].kind == TokenKind::Literal;
    }
    return literal;
}

/*
 * [temp.type]/1: template-ids are the same type when their constant template
 * arguments are equivalent in value, however written: each argument below e
 * that only_literals, with its value's and type's hash
 */
void SemanticAnalysis::literal_arguments(SyntaxElement e,
                                         OwnedArray<LiteralArgument> &out)
{
    if (!e.is_node())
        return;
    const bool list = e.is(SyntaxKind::TemplateArgumentList);
    for (SyntaxElement x : e.elements()) {
        if (!list || !only_literals(x)) {
            literal_arguments(x, out);
            continue;
        }
        LiteralArgument one;
        if (x.is_token()) {
            one.first = x.token();
            one.end = one.first + 1;
        } else {
            one.first = x.first_token();
            one.end = tree[x.index()].end_token;
        }
        bool known = false;
        for (const LiteralArgument &k : known_literal_arguments)
            if (k.first == one.first && k.end == one.end) {
                out.append(k);
                known = true;
                break;
            }
        if (known)
            continue;
        ScopedValue<unsigned> quiet(diagnostics.suppressed,
                                    diagnostics.suppressed + 1);
        ExpressionMeaning m;
        if (expression(x, m) != AnalysisResult::WellFormed ||
            m.evaluation != Constness::Constant || !is_integral(m.type))
            continue;
        one.hash =
            (m.value * 0x9e3779b97f4a7c15ull) ^ m.type.unqualified().index();
        known_literal_arguments.append(one);
        out.append(one);
    }
}

/* the tokens of a, each name env binds replaced by what it stands for, each
   literal template argument by its value */
uint64_t
SemanticAnalysis::constraint_mapping(SyntaxElement a,
                                     const OwnedArray<ConstraintBinding> &env)
{
    OwnedArray<LiteralArgument> literals;
    literal_arguments(a, literals);
    uint64_t h = 0xcbf29ce484222325ull;
    TokenIndex first = 0, end = 0;
    if (a.is_token()) {
        first = a.token();
        end = first + 1;
    } else {
        first = a.first_token();
        end = tree[a.index()].end_token;
    }
    bool alone = end == first + 1;
    for (TokenIndex t = first; t < end; t++) {
        auto x = static_cast<uint64_t>(tokens[t].kind);
        bool replaced = false;
        for (const LiteralArgument &l : literals)
            if (l.first == t) {
                h = (h ^ l.hash) * 0x100000001b3ull;
                t = l.end - 1;
                replaced = true;
            }
        if (replaced)
            continue;
        if (tokens[t].kind == TokenKind::Identifier) {
            uint32_t name = tokens.identifier(t);
            x = name;
            for (const ConstraintBinding &b : env)
                if (b.name == name) {
                    if (alone)
                        return b.value;
                    x = b.value;
                }
        } else if (tokens[t].kind == TokenKind::OperatorOrPunctuator) {
            x = static_cast<uint64_t>(tokens[t].op_or_punc) << 8;
        }
        h = (h ^ x) * 0x100000001b3ull;
    }
    return h;
}

/* the atoms of partial specialization s's associated constraints
   ([temp.constr.decl]/3), its parameters mapped by position */
void SemanticAnalysis::specialization_atoms(uint32_t s,
                                            OwnedArray<uint64_t> &atoms)
{
    const FunctionTemplate ft = function_templates[TemplateRef::from_number(s)];
    sema::Scope scope = declaring_scope(ft.entity);
    OwnedArray<ConstraintBinding> env;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        Optional<sema::Declared> p = template_parameters_of(ft)[i];
        env.append(
            ConstraintBinding{.name = entity_table[p].name, .value = i + 1});
    }
    disjunctions_expanded = 0;
    for (auto [i, parameter_node] : enumerate(template_parameter_nodes.run(
             ft.first_parameter, ft.parameter_count))) {
        TemplateParameterParts parts;
        if (!template_parameter_form(parameter_node, parts) ||
            !parts.constraint)
            continue;
        SyntaxElement q = parts.constraint;
        uint32_t at = 0;
        Optional<sema::Scope> from = optional_scope(scope);
        if (!q.is_token() && q.size() >= 2 &&
            first_element(q.elements()).is(SyntaxKind::NestedNameSpecifier)) {
            at = 1;
            from = optional_scope(constraint_qualifier(
                scope_at(index_of(from)), first_element(q.elements())));
        }
        SyntaxElement name = q;
        if (!q.is_token())
            name = first_element(q.elements(at));
        TemplateRef ct;
        if (name.is_token()) {
            Optional<sema::Declared> named = constraint_member_concept(
                scope_at(index_of(from)), name.token());
            if (named)
                ct = concept_of(named);
        }
        if (!ct) {
            conjoin_atom(atoms, constraint_mapping(q, env) ^
                                    (static_cast<uint64_t>(i + 1) << 32));
            continue;
        }
        OwnedArray<uint64_t> arguments;
        arguments.append(i + 1);
        if (!q.is_token()) {
            OwnedArray<SyntaxElement> angled;
            between_angles(q, angled, at + 2);
            for (SyntaxElement part : angled)
                arguments.append(concept_argument_mapping(part, env));
        }
        concept_atoms(ct, arguments, atoms, 0);
    }
    if (SyntaxElement head = head_constraint(ft.declaration))
        constraint_atoms(head, scope, env, atoms, 0);
}

/* [temp.constr.order]: whether specialization s's constraints subsume t's
   and are not subsumed by them */
bool SemanticAnalysis::more_constrained_specialization(uint32_t s, uint32_t t)
{
    OwnedArray<uint64_t> a, b;
    specialization_atoms(s, a);
    specialization_atoms(t, b);
    return atoms_subsume(a, b) && !atoms_subsume(b, a);
}

/*
 * [temp.class.order]/1: "For two class template partial specializations,
 * the first is more specialized than the second if, given the following
 * rewrite to two function templates, the first function template is more
 * specialized than the second according to the ordering rules for function
 * templates": each a function of one parameter, the class template's
 * specialization for the partial specialization's arguments.  Deducing
 * one such parameter from the other ([temp.deduct.type]/9) is deducing
 * t's arguments from s's.
 */
bool SemanticAnalysis::class_at_least_as_specialized(uint32_t s, uint32_t t,
                                                     bool &unknown,
                                                     OrderingDeduction &found)
{
    OrderingScope deducing(ordering, found);
    const FunctionTemplate ss = function_templates[TemplateRef::from_number(s)];
    const FunctionTemplate tt = function_templates[TemplateRef::from_number(t)];
    if (ss.pattern_count != tt.pattern_count) {
        unknown = true;
        return false;
    }
    std::array<const uint32_t, 2> firsts = {ss.first_pattern, tt.first_pattern};
    for (uint32_t i = 0; i < ss.pattern_count; i++)
        for (auto first : common::vspan(firsts.data(), 2)) {
            const TemplateArgument a = template_arguments[first + i];
            if (a.kind == TemplateArgument::KindT::Pack) {
                if (a.count == UINT32_MAX) {
                    unknown = true;
                    continue;
                }
                for (auto [j, argument] :
                     enumerate(pack_arguments.run(a.value, a.count))) {
                    const TemplateArgument e = argument;
                    /* an expansion of a pack's own name, last */
                    if (is_expansion_element(e) && j + 1 == a.count &&
                        e.value != UINT32_MAX)
                        continue;
                    /* a non-type element: a constant, or a non-type
                       parameter's name, deduced as one outside a pack
                       (V8's GetResultLocationAndSizeHelper<index,
                       OperandType::kRegOut, operands...> beside <index,
                       operand, operands...>); an expression of
                       parameters is not ordered */
                    if (e.kind == TemplateArgument::KindT::Value) {
                        if (e.template_entity &&
                            entity_table[e.template_entity].kind ==
                                Entity::Kind::DependentValue)
                            unknown = true;
                        continue;
                    }
                    if (e.kind != TemplateArgument::KindT::TemplateName &&
                        (e.kind != TemplateArgument::KindT::Type ||
                         !orderable(e.type, false)))
                        unknown = true;
                }
            } else if (a.kind == TemplateArgument::KindT::Type &&
                       !orderable(a.type, false) &&
                       !dependent_member_type(a.type)) {
                unknown = true;
            }
        }
    if (unknown)
        return false;
    /* [temp.deduct.type]/5.1: a typename-specifier's qualified-id
       (enable_if_t<C<T>::value>) is a non-deduced context: it deduces
       nothing, and the other's argument is not compared with it; its
       parameters must be deduced elsewhere (llvm's CastInfo<To, From,
       enable_if_t<!is_simple_type<From>::value>> against a specialization
       for one From) */
    bool non_deduced = false;
    OwnedArray<uint32_t> expression_positions;
    OwnedArray<TemplateArgument> d;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < tt.parameter_count; i++) {
        d.append(TemplateArgument());
        set.append(false);
    }
    for (uint32_t i = 0; i < ss.pattern_count; i++) {
        const TemplateArgument x = template_arguments[tt.first_pattern + i];
        const TemplateArgument y = template_arguments[ss.first_pattern + i];
        if (x.kind != y.kind)
            return false;
        if (x.kind == TemplateArgument::KindT::Pack) {
            if (!deduce_pack_argument(x, y, d, set))
                return false;
            continue;
        }
        if (x.kind == TemplateArgument::KindT::Type) {
            if (dependent_member_type(x.type)) {
                /* [temp.deduct.type]/5.1: both are non-deduced: neither
                   deduces nor is compared (clang), the ordering is the
                   other arguments' (boost asio's call_traits<..., void(P0,
                   P1), enable_if_t<...>> beside a trailing pack's); a tie
                   of the rest is not told by the conditions, which only a
                   use decides */
                if (dependent_member_type(y.type) && ordering)
                    ordering->non_deduced_pair = true;
                non_deduced = true;
                continue;
            }
            if (!deduce_type(x.type, y.type, d, set, true))
                return false;
            continue;
        }
        if (!x.template_entity) {
            if (!(x == y))
                return false;
            continue;
        }
        /* [temp.deduct.type]/5.3: an expression of parameters (I * 2)
           is a non-deduced context, compared once the rest is deduced */
        if (entity_table[x.template_entity].kind ==
            Entity::Kind::DependentValue) {
            expression_positions.append(i);
            continue;
        }
        if (x.value >= d.size()) {
            unknown = true;
            return false;
        }
        if (!placeholder_type_deduces(x.type, y.type))
            return false;
        if (set[x.value]) {
            if (!(d[x.value] == y))
                return false;
            continue;
        }
        d[x.value] = y;
        set[x.value] = true;
    }
    if (non_deduced)
        for (uint32_t i = 0; i < tt.parameter_count; i++)
            /* ([temp.deduct.type]/10: a parameter pack the other has no
               element for is deduced as an empty pack) */
            if (!set[i] &&
                !template_parameter_is_pack(tt.first_parameter + i)) {
                unknown = true;
                return false;
            }
    if (expression_positions.empty())
        return true;
    /* [temp.over.link]/5, [temp.class.order] (CWG1315): the deduced
       arguments substituted, an expression is the other's where the two
       are equivalent, one structure of parameters by position
       (dependent_value_entity): known where each parameter of t is
       deduced to s's of its position */
    for (uint32_t i : expression_positions) {
        const TemplateArgument x = template_arguments[tt.first_pattern + i];
        const TemplateArgument y = template_arguments[ss.first_pattern + i];
        OwnedArray<uint32_t> named;
        if (!structure_parameter_positions(entity_table[x.template_entity].name,
                                           named)) {
            unknown = true;
            return false;
        }
        for (uint32_t k : named)
            if (k >= tt.parameter_count || !set[k] ||
                !deduced_to_same_position(d[k], k)) {
                unknown = true;
                return false;
            }
        if (!y.template_entity || entity_table[y.template_entity].kind !=
                                      Entity::Kind::DependentValue) {
            unknown = true;
            return false;
        }
        if (x.template_entity != y.template_entity &&
            entity_table[x.template_entity].name !=
                entity_table[y.template_entity].name)
            return false;
    }
    return true;
}

/* [temp.over.link]/5: the positions of the template parameters
   expression structure s names (expression_structure), which equivalence
   of two such expressions maps one to the other; false where it has a
   part not known here */
bool SemanticAnalysis::structure_parameter_positions(
    uint32_t s, OwnedArray<uint32_t> &positions) const
{
    OwnedArray<uint32_t> pending;
    pending.append(s);
    while (!pending.empty()) {
        uint32_t part = pending.back();
        pending.resize(pending.size() - 1);
        if (!part)
            continue;
        uint32_t tag = 0, a = 0, b = 0;
        uint64_t word = 0;
        expression_structure_parts(part, tag, word, a, b);
        /* (a literal: TagLiteral plus its kind) */
        if (tag >= TagLiteral)
            continue;
        switch (tag) {
        case TagParameter:
        case TagSizeofParameter:
        case TagAlignofParameter:
        case TagTypeParameter:
            positions.append(static_cast<uint32_t>(word));
            break;
        case TagNode:
        case TagDerivedType:
            pending.append(a);
            break;
        case TagChildren:
            pending.append(a);
            pending.append(b);
            break;
        case TagNone:
        case TagToken:
        case TagEntity:
        case TagIdentifier:
        case TagFloating:
            break;
        default:
            return false;
        }
    }
    return true;
}

/* whether a deduced argument is the other specialization's own parameter
   at position k (a non-type one's name, or a type parameter) */
bool SemanticAnalysis::deduced_to_same_position(const TemplateArgument &a,
                                                uint32_t k) const
{
    if (a.kind == TemplateArgument::KindT::Value)
        return a.template_entity &&
               entity_table[a.template_entity].kind == Entity::Kind::None &&
               entity_table[a.template_entity].template_record && a.value == k;
    if (a.kind != TemplateArgument::KindT::Type || a.type.cv())
        return false;
    const struct Type &r = type_table[a.type.unqualified()];
    return r.kind == Type::Kind::TemplateParameter && r.entity &&
           entity_table[r.entity].value == k;
}

/* a typename-specifier's type: T::type, enable_if_t<C>'s */
bool SemanticAnalysis::dependent_member_type(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    return r.kind == Type::Kind::Dependent &&
           entity_table[r.entity].kind == Entity::Kind::DependentMember;
}

} // namespace cplusplus
