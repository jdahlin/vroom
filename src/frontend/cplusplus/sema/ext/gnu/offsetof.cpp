/*
 * offsetof.cpp: [ext:gnu_offsetof] (GCC manual 6.53, Support for
 * offsetof): the primitive <cstddef>'s offsetof expands to
 * ([support.types.layout]/1: "The macro offsetof(type, member-designator)
 * ... accepts a restricted set of type arguments"; libc++ applies it to
 * classes that are not standard-layout too, which GCC and clang allow).
 *
 *     primary-expression:
 *         gnu-offsetof-expression
 *
 *     gnu-offsetof-expression:
 *         __builtin_offsetof ( type-id , gnu-offsetof-member-designator )
 *
 *     gnu-offsetof-member-designator:
 *         identifier
 *         gnu-offsetof-member-designator . identifier
 *         gnu-offsetof-member-designator [ expression ]
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/* the member `name` of class c or of its base classes
   ([class.member.lookup]): added to found, its subobject's offset in c to
   offset.  False for a virtual base, whose offset is not one of the class */
bool SemanticAnalysis::offsetof_member(sema::Class c, uint32_t name,
                                       uint64_t at,
                                       OwnedArray<EntityIndex> &found,
                                       uint64_t &offset)
{
    EntityIndex member = declared_in(c, name, LookupFilter::Any);
    if (member) {
        found.append(member);
        offset = at;
        return true;
    }
    for (sema::Base base_index : c.bases(*this)) {
        const Entity &b = entity_table[base_index];
        const struct Type &t = type_table[base_index.type(*this).unqualified()];
        if (base_index.is_virtual(*this) || t.kind != Type::Kind::ClassType ||
            !offsetof_member(class_of(t.entity), name, at + b.details().offset,
                             found, offset))
            return false;
    }
    return true;
}

/* [ext:gnu_offsetof] a prvalue of type std::size_t, a constant: the
   offset in bytes of the designated subobject from the start of an
   object of the type.  A member of a virtual base, or one found in more
   than one base subobject, is not handled yet; a template's own operand is
   dependent, analysed when it is instantiated */
AnalysisResult SemanticAnalysis::gnu_offsetof(SyntaxRef n, ExpressionMeaning &m)
{
    VTRY_VALUE(t, type_id(first_element(n.elements(2))));
    if (depends_on_template_parameter(t))
        return not_supported_because(n, "temp.dep.constexpr",
                                     "offsetof in a dependent type");
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    uint64_t offset = 0;
    /* the part of the offset known only when the program runs: a
       subscript that is no constant times its element's size, summed
       ([impl.clang] the expression is then no constant) */
    ExpressionMeaning dynamic;
    bool has_dynamic = false;
    /* node[4 .. child_count - 1): the member-designator */
    OwnedArray<SyntaxElement> part;
    listed_elements(n, part);
    for (uint32_t i = 4; i + 1 < n.size(); i++) {
        SyntaxElement c = part[i];
        if (c.is(PreprocessingOpOrPunc::Dot))
            continue;
        const struct Type record = type_table[t.unqualified()];
        if (c.is(PreprocessingOpOrPunc::LeftBracket)) {
            if (record.kind != Type::Kind::Array)
                return ill_formed(n,
                                  "a subscript in the member-designator "
                                  "shall designate an array element",
                                  "ext.gnu");
            ExpressionMeaning e;
            AnalysisResult r = expression(part[++i], e);
            if (r == AnalysisResult::WellFormed)
                r = operand_value(n, e);
            bool constant = false;
            if (r != AnalysisResult::WellFormed)
                return r;
            if (is_integral(e.type))
                VTRY_SET(r, integral_constant_expression(n, e, constant));
            if (!constant && !is_integral(e.type))
                return not_supported_because(
                    n, "ext.gnu",
                    "offsetof with an array index that is not an integral "
                    "constant");
            i++; /* ] */
            t = record.operand;
            if (!constant) {
                ExpressionMeaning size = integer_constant(
                    size_fundamental_type(), size_of_type(t), n.first_token());
                ExpressionMeaning scaled;
                VTRY(sr, builtin_binary(n, n.first_token(),
                                        PreprocessingOpOrPunc::Star, e, size,
                                        scaled));
                if (has_dynamic) {
                    ExpressionMeaning sum;
                    VTRY(ar, builtin_binary(n, n.first_token(),
                                            PreprocessingOpOrPunc::Plus,
                                            dynamic, scaled, sum));
                    dynamic = sum;
                } else {
                    dynamic = scaled;
                }
                has_dynamic = true;
                continue;
            }
            offset += static_cast<uint64_t>(
                          integer_value(b, fundamental_of(e.type), e.value)) *
                      size_of_type(t);
            continue;
        }
        require_complete(declared_or_none(record.entity));
        if (record.kind != Type::Kind::ClassType ||
            !entity_table[record.entity].details().size)
            return ill_formed(n, "offsetof requires a complete class type",
                              "ext.gnu");
        OwnedArray<EntityIndex> found;
        uint64_t base_offset = 0;
        if (!offsetof_member(class_of(record.entity),
                             tokens.identifier(c.token()), 0, found,
                             base_offset) ||
            found.size() != 1) {
            /* [impl.clang] a data member of a virtual base: "invalid
               application of 'offsetof' to a field of a virtual base" */
            LookupResult named = lookup_qualified(scope_at(record.entity),
                                                  tokens.identifier(c.token()),
                                                  LookupFilter::Any);
            if (named.entity && !named.ambiguous && !named.unknown &&
                entity_table[index_of(named.entity)].kind ==
                    Entity::Kind::Variable &&
                entity_table[index_of(named.entity)].nonstatic_member &&
                virtual_base_of(
                    class_of(record.entity),
                    class_of(entity_table[index_of(named.entity)].enclosing)))
                return ill_formed(n, "offsetof of a field of a virtual base",
                                  "ext.gnu");
            return not_supported_because(
                n, "ext.gnu",
                "offsetof of a member name not found once in the class and "
                "its non-virtual bases");
        }
        EntityIndex member = found[0];
        offset += base_offset;
        const Entity &e = entity_table[member];
        if (e.kind != Entity::Kind::Variable || !e.nonstatic_member ||
            e.details().anonymous_object)
            return not_supported_because(n, "ext.gnu",
                                         "offsetof of a name that is not a "
                                         "plain non-static data member");
        offset += e.details().offset;
        /* [class.union.anon]/1: a member of an anonymous union is one of the
           class whose member its unnamed object is, at that object's offset
           (and so on, outwards) */
        EntityIndex member_of = e.enclosing;
        while (entity_table[member_of].details().anonymous_object) {
            const Entity &object = entity_table
                [entity_table[member_of].details().anonymous_object];
            offset += object.details().offset;
            member_of = object.enclosing;
        }
        t = e.type;
    }
    m = integer_constant(size_fundamental_type(), offset, n.first_token());
    if (has_dynamic) {
        ExpressionMeaning constant_part = m;
        VTRY(dr, builtin_binary(n, n.first_token(), PreprocessingOpOrPunc::Plus,
                                dynamic, constant_part, m));
    }
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
