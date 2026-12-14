/*
 * typename-specifier.cpp: [temp.res] Name resolution.
 *
 *     typename-specifier:
 *         typename nested-name-specifier identifier
 *         typename nested-name-specifier template_opt simple-template-id
 *
 * [temp.res]/2: "A name used in a template declaration or definition and
 * that is dependent on a template-parameter is assumed not to name a type
 * unless the applicable name lookup finds a type name or the name is
 * qualified by the keyword typename."  [temp.names]/4: in a
 * typename-specifier "a < token is always assumed to introduce a
 * template-argument-list".  Which names are assumed to name a type without
 * typename ([temp.res]/4-5) is decided where they are
 * (decl_specifier_facts::implicit_typename, parser::type_id_only).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [temp.res]/3: "A typename-specifier denotes the type or class template
 * denoted by the simple-type-specifier ([dcl.type.simple]) formed by
 * omitting the keyword typename.  The usual qualified name lookup
 * ([basic.lookup.qual]) is used to find the qualified-id even in the
 * presence of typename."  With a dependent nested-name-specifier the name
 * is a member of an unknown specialization ([temp.dep.type]/6), a
 * dependent type (/9), known per specialization, where the declaration is
 * analysed again with the template-parameters' names bound to the
 * arguments.  Otherwise the name found shall be a type ([impl.clang] clang
 * rejects one that is not, at the instantiation; analysis says not supported).
 */
AnalysisResult SemanticAnalysis::typename_type(SyntaxRef n, TypeIndex &type,
                                               Qualifiers &cv)
{
    type = nullptr;
    cv = cv_none;
    /* a type-requirement ([expr.prim.req.type]) is one with a ';' */
    uint32_t count = n.size();
    if (n.is(SyntaxKind::TypeRequirement))
        count--;
    if (n.is(SyntaxKind::TypeRequirement) && count == 2 &&
        first_element(n.elements(1)).is(SyntaxKind::SimpleTemplateId))
        return template_type(first_element(n.elements(1)), nullptr, false, type,
                             cv);
    if (count < 3 || count > 4 ||
        !first_element(n.elements(1)).is(SyntaxKind::NestedNameSpecifier))
        return not_supported_because(
            n, "temp.res", "a typename-specifier of an unhandled form");
    SyntaxElement last = first_element(n.elements(count - 1));
    if (last.is(SyntaxKind::SimpleTemplateId)) {
        /* typename nested-name-specifier template_opt simple-template-id:
           [temp.names]/1's template of the class or namespace named (a
           member alias template, a member class template).  Of a
           dependent nested-name-specifier ([temp.res]/5, [temp.names]/5:
           typename T::template X<U>), a dependent type known by how it
           is written; an instantiation looks the template up in the
           substituted class */
        VTRY_VALUE(scope,
                   nested_name_specifier(first_element(n.elements(1)), true));
        if (scope.dependent) {
            if (n.is(SyntaxKind::TypeRequirement)) {
                const struct Type &qr = type_table[scope.dependent];
                if (qr.kind == Type::Kind::ClassType) {
                    scope.entity = qr.entity;
                    scope.dependent = nullptr;
                }
            }
            if (scope.dependent) {
                type = dependent_written_type(n);
                return AnalysisResult::WellFormed;
            }
        }
        if (!scope.entity)
            return not_supported_because(
                n, "temp.res",
                "a typename-specifier whose nested-name-specifier names no "
                "scope");
        return with_value(
            injected_template_id, InjectedTemplateId::Typename,
            [&] { return template_type(last, scope.entity, true, type, cv); });
    }
    if (count != 3)
        return not_supported_because(
            n, "temp.res",
            "a typename-specifier with extra tokens before its last name");
    if (!first_element(n.elements(2)).is_identifier())
        return not_supported_because(
            n, "temp.res",
            "a typename-specifier whose last name is not an identifier");
    TokenIndex t = first_element(n.elements(2)).token();
    uint32_t name = tokens.identifier(t);
    VTRY_VALUE(scope,
               nested_name_specifier(first_element(n.elements(1)), true));
    if (scope.dependent) {
        if (scope.pattern) {
            LookupResult declared =
                lookup_qualified(scope.pattern, name, LookupFilter::Any);
            if (declared.entity)
                bind_used(t, declared.entity);
        }
        type = dependent_member_type(scope.dependent, name);
        return AnalysisResult::WellFormed;
    }
    LookupResult found =
        lookup_qualified(scope.entity, name, LookupFilter::Any);
    if (found.ambiguous)
        return ill_formed_at_token(t,
                                   "the use of a name is ill-formed if it "
                                   "does not allow a unique declaration to "
                                   "be chosen from those found in the "
                                   "namespaces",
                                   "namespace.qual");
    EntityIndex e = found.entity;
    if (!e && !found.unknown) {
        VTRY(m, missing_member(t, scope.entity));
    }
    return named_member_type(n, t, e, "temp.res", type, cv, false,
                             scope.entity);
}

/* [temp.deduct]/11: "Attempting to use a type in a nested-name-specifier
   of a qualified-id when that type does not contain the specified member"
   (a deduction failure): name t not found in class scope, substituting */
AnalysisResult SemanticAnalysis::missing_member(TokenIndex t, EntityIndex scope)
{
    if (!substituting || !scope)
        return AnalysisResult::WellFormed;
    /* [basic.lookup.qual]/1: an enumeration may be named before ::, its
       members are its enumerators ([dcl.enum]/10): any other name is not
       found, a substitution failure ([temp.deduct]/8) */
    if (entity_table[scope].kind == Entity::Kind::Enumeration &&
        !entity_table[scope].unknown_names)
        return ill_formed_at_token(t,
                                   "the name shall represent a member of "
                                   "that enumeration",
                                   "basic.lookup.qual");
    if (entity_table[scope].kind != Entity::Kind::ClassType ||
        !entity_table[scope].defined || entity_table[scope].unknown_names)
        return AnalysisResult::WellFormed;
    return ill_formed_at_token(t,
                               "the name shall represent one or more "
                               "members of that class or of one of its "
                               "base classes",
                               "class.qual");
}

/* [temp.dep.type]/9: typename Q::name for a dependent Q; [temp.over.link]
   compares declarations by their types, so the same Q and name give the
   same type */
TypeIndex SemanticAnalysis::dependent_member_type(TypeIndex qualifier,
                                                  uint32_t name)
{
    return dependent_type(dependent_members, dependent_members_by_operand,
                          Entity::Kind::DependentMember, name,
                          qualifier.index());
}

/* a dependent type of kind, hash-consed in list on name and value: the
   same for the same parts ([temp.over.link]) */
TypeIndex SemanticAnalysis::dependent_type(OwnedArray<EntityIndex> &list,
                                           RecordChains &by_operand,
                                           Entity::Kind kind, uint32_t name,
                                           uint64_t value)
{
    /* (by_operand indexes list by the low 32 bits of value, the operand's
       type: a scan of all of it was 4% of a V8 TU's analysis, and a chain
       by name is long for type and value) */
    auto operand_of = [this](EntityIndex e) {
        return static_cast<uint32_t>(entity_table[e].value);
    };
    by_operand.update(list, operand_of);
    for (uint32_t i = by_operand.first(static_cast<uint32_t>(value)); i;
         i = by_operand.after(i)) {
        EntityIndex e = list[i - 1];
        if (entity_table[e].value == value && entity_table[e].name == name)
            return entity_table[e].type.unqualified();
    }
    EntityIndex e = entity_table.make(kind, name, nullptr);
    entity_table[e].value = value;
    entity_table[e].type = QualifiedType::make(
        type_table.of_entity(Type::Kind::Dependent, e), cv_none);
    list.append(e);
    return entity_table[e].type.unqualified();
}

} // namespace cplusplus
