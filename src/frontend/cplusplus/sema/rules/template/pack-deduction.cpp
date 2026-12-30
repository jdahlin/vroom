/*
 * pack-deduction.cpp: [temp.deduct.type]/8-/10 lists of template arguments
 * and function parameters matched, and the packs their expansions deduce.
 *
 * "If Pi is a pack expansion, then the pattern of Pi is compared with each
 * remaining argument in the template argument list of A.  Each comparison
 * deduces template arguments for subsequent positions in the template
 * parameter packs expanded by Pi." (/9)
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_template;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* `list`, an argument list, with its Packs' elements in place */
void TemplateRules::flatten(Specialization list,
                            ScratchFrame<TemplateArgument> &out) const
{
    for (TemplateArgument argument : list.arguments()) {
        if (argument.kind == TemplateArgumentKind::Pack)
            flatten(context.elements(argument), out);
        else
            out.append(argument);
    }
}

PackDeduction::PackDeduction(TemplateRules &rules,
                             const TemplateArgument &pattern,
                             ScratchFrame<Deduced> &deduced)
    : rules(rules), deduced(deduced)
{
    UnexpandedPacks named;
    unexpanded_packs(rules.context, pattern, named);
    for (const UnexpandedPack &pack : named)
        if (pack.parameter && pack.parameter->depth == rules.depth) {
            indices.append(pack.parameter->index);
            earlier.append(deduced[pack.parameter->index]);
        }
}

/* the elements specified or deduced for the `j`th pack before */
Optional<Specialization> PackDeduction::before(uint32_t j) const
{
    if (!earlier[j].found ||
        earlier[j].argument.kind != TemplateArgumentKind::Pack)
        return none_value;
    return rules.context.elements(earlier[j].argument);
}

void PackDeduction::begin_element()
{
    for (uint32_t j = 0; j < indices.size(); j++) {
        Deduced start;
        /* [temp.arg.explicit]/9: "Template argument deduction can extend
           the sequence of template arguments corresponding to a template
           parameter pack, even when the sequence contains explicitly
           specified template arguments." */
        auto given = before(j);
        if (given && count < given->argument_count() &&
            (earlier[j].explicit_ || count < earlier[j].specified))
            start = {.argument = given->argument(count),
                     .found = true,
                     .explicit_ = true};
        deduced.set(indices[j], start);
    }
}

void PackDeduction::end_element(bool expansion)
{
    for (uint32_t index : indices) {
        Deduced one = deduced[index];
        if (one.found)
            one.argument.expansion = expansion || one.argument.expansion;
        else
            undeduced = true;
        elements.append(one.argument);
    }
    count++;
}

bool PackDeduction::finish()
{
    for (uint32_t j = 0; j < indices.size(); j++) {
        /* (used in non-deduced contexts alone here) */
        if (undeduced) {
            deduced.set(indices[j], earlier[j]);
            continue;
        }
        OwnedArray<TemplateArgument> mine;
        for (uint32_t k = 0; k < count; k++)
            mine.append(elements[k * indices.size() + j]);
        auto given = before(j);
        if (earlier[j].explicit_ && given)
            for (uint32_t k = count; k < given->argument_count(); k++)
                mine.append(given->argument(k));
        /* [over.match.class.deduct]/1: "the number of elements in a
           trailing parameter pack is only deduced from the number of
           remaining function arguments if it is not otherwise deduced" */
        if (trailing_of_aggregate && given && !earlier[j].explicit_) {
            if (count > given->argument_count())
                return false;
            for (uint32_t k = 0; k < count; k++)
                if (!rules.same(given->argument(k), mine[k]))
                    return false;
            deduced.set(indices[j], earlier[j]);
            continue;
        }
        TemplateArgument whole =
            Specializations(rules.context).pack({mine.data(), mine.size()});
        /* /2: "If ... deduction yields more than one possible value, ...
           template argument deduction fails." */
        if (earlier[j].found && !earlier[j].explicit_ &&
            !rules.same(earlier[j].argument, whole))
            return false;
        uint32_t specified = earlier[j].specified;
        if (earlier[j].explicit_ && given)
            specified = given->argument_count();
        deduced.set(indices[j],
                    {.argument = whole, .found = true, .specified = specified});
    }
    return true;
}

/* [temp.type]/1, /2: two template arguments are the same */
bool TemplateRules::same(const TemplateArgument &a,
                         const TemplateArgument &b) const
{
    return a == b || sema::equivalent(context, a, b) == Equivalence::Same;
}

/* [temp.deduct.type]/10, of the parameters of a function declaration: P
   "is adjusted if it is a forwarding reference ([temp.deduct.call]) and
   Ai is an lvalue reference, in which case the type of Pi is changed to be
   the template parameter type (i.e., T&& is changed to simply T)" */
TemplateArgument TemplateRules::adjusted_parameter(TemplateArgument p,
                                                   const TemplateArgument &a)
{
    if (p.kind != TemplateArgumentKind::Type ||
        a.kind != TemplateArgumentKind::Type)
        return p;
    auto written = context.bound_type(p.type).as_reference();
    auto given = context.bound_type(a.type).as_reference();
    if (!written || !given || written->is_lvalue() || !given->is_lvalue())
        return p;
    Type referred = written->referred();
    if (!referred.as_template_parameter() || referred.qualifiers().any())
        return p;
    TemplateArgument adjusted = TemplateArgument::of_type(referred);
    adjusted.expansion = p.expansion;
    return adjusted;
}

/* [temp.deduct.type]/9: "If P has a form that contains <T> or <i>, then
   each argument Pi of the respective template argument list of P is
   compared with the corresponding argument Ai of the corresponding template
   argument list of A.  If the template argument list of P contains a pack
   expansion that is not the last template argument, the entire template
   argument list is a non-deduced context.  If Pi is a pack expansion, then
   the pattern of Pi is compared with each remaining argument in the
   template argument list of A. ... During partial ordering, if Ai was
   originally a pack expansion: if P does not contain a template argument
   corresponding to Ai then Ai is ignored; otherwise, if Pi is not a pack
   expansion, template argument deduction fails." (/10 the same of a
   function type's parameters) */
bool TemplateRules::deduce_list(CheckedSpan<const TemplateArgument> pattern,
                                CheckedSpan<const TemplateArgument> actual,
                                ScratchFrame<Deduced> &deduced,
                                bool declared_parameters)
{
    for (uint32_t i = 0; i + 1 < pattern.size(); i++)
        if (pattern[i].expansion)
            return true;
    bool expands = !pattern.empty() && pattern[pattern.size() - 1].expansion;
    uint32_t fixed = pattern.size();
    if (expands)
        fixed--;
    uint32_t given = actual.size();
    if (ordering && given == fixed + 1 && !expands &&
        actual[given - 1].expansion) {
        ignored_expansion = true;
        given--;
    }
    if (given < fixed || (!expands && given != fixed))
        return false;
    for (uint32_t i = 0; i < fixed; i++) {
        TemplateArgument p = pattern[i];
        if (declared_parameters)
            p = adjusted_parameter(p, actual[i]);
        if (actual[i].expansion)
            return false;
        if (declared_parameters && names_specified_alone(p, deduced))
            continue;
        if (!deduce_argument(p, actual[i], deduced))
            return false;
    }
    if (!expands)
        return true;
    TemplateArgument repeated = pattern[fixed];
    repeated.expansion = false;
    PackDeduction pack(*this, repeated, deduced);
    for (uint32_t i = fixed; i < given; i++) {
        TemplateArgument element = actual[i];
        element.expansion = false;
        pack.begin_element();
        TemplateArgument p = repeated;
        if (declared_parameters)
            p = adjusted_parameter(p, element);
        bool specified =
            declared_parameters && names_specified_alone(p, deduced);
        if (!specified && !deduce_argument(p, element, deduced))
            return false;
        pack.end_element(actual[i].expansion);
    }
    return pack.finish();
}

} // namespace cplusplus::sema

} // extern "C++"
