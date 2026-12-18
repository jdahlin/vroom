/*
 * user-defined-conversion.cpp: which user-defined conversion converts an
 * object: [over.match.copy], [over.match.conv], [over.match.ref] and
 * [over.ics.user].
 *
 * The conversion functions of the source's class and the converting
 * constructors of the target's are OverloadCandidates, chosen by
 * best_viable_function.  The conversion sequence made names the function
 * chosen; converting an initializer calls that one.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

using Sequence = SemanticAnalysis::ConversionSequence;

/* an answer analysis does not have: of a user-defined conversion, if any */
Sequence undecided()
{
    Sequence s;
    s.kind = Sequence::Form::Unknown;
    s.user_defined_if_viable = true;
    return s;
}

} // namespace

/* [over.match.copy]/1.2, [over.match.conv]/1, [over.match.ref]/1: the
   conversion functions of a's class that yield what a standard conversion
   sequence takes to the type to (a class: itself or one derived from it);
   "for direct-initialization", explicit ones that yield the type itself or
   what a qualification conversion takes to it.  False when not known */
bool SemanticAnalysis::conversion_function_candidates(
    const ExpressionMeaning &a, QualifiedType to, bool direct,
    OwnedArray<OverloadCandidate> &candidates)
{
    const struct Type source = type_table[a.type.unqualified()];
    if (source.kind != Type::Kind::ClassType)
        return true;
    OwnedArray<sema::Function> functions;
    OwnedArray<EntityIndex> templates;
    require_complete(declared_or_none(source.entity));
    conversion_receiver = source.entity;
    if (!visible_conversion_functions(class_of(source.entity), functions,
                                      templates) ||
        !deduce_conversion_templates(templates, to, functions, !direct))
        return false;
    const QualifiedType plain =
        QualifiedType::make(referenced_type(to).unqualified(), cv_none);
    /* (before C++17 the copy constructor's parameter takes the result of an
       implicit one in a class's direct-initialization) */
    const bool explicit_only =
        direct &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus17 &&
        type_table[to.unqualified()].kind == Type::Kind::ClassType;
    for (sema::Function f : functions) {
        if (explicit_only && !entity_table[f].explicit_)
            continue;
        const ExpressionMeaning yields =
            conversion_function_result(function_of(f));
        /* [dcl.spec.auto]/11: a return type not deduced yet */
        if (contains_placeholder(yields.type))
            return false;
        if (entity_table[f].explicit_ &&
            (!direct ||
             (yields.type.unqualified() != plain.unqualified() &&
              !qualification_convertible(
                  QualifiedType::make(yields.type.unqualified(), cv_none),
                  plain))))
            continue;
        OverloadCandidate one;
        one.function = f;
        one.type = entity_table[f].type;
        one.member = true;
        one.second = implicit_conversion_sequence(yields, to, false);
        if (one.second.kind == Sequence::Form::Unknown)
            return false;
        if (one.second.kind == Sequence::Form::Standard)
            candidates.append(one);
    }
    return true;
}

/* [over.match.copy]/1.1: the converting constructors of class c that may take
   the argument a, the specializations of its constructor templates included.
   False when not known */
bool SemanticAnalysis::converting_constructor_candidates(
    const ExpressionMeaning &a, sema::Class c,
    OwnedArray<OverloadCandidate> &candidates)
{
    require_complete(c);
    /* [temp.mem]/1: one only declared is a candidate too */
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        entity_table[c].details().constructor_template)
        return false;
    for (sema::Function ctor : c.constructors(*this)) {
        if (ctor.explicit_function(*this) ||
            entity_table[ctor].constraint_unsatisfied ||
            ignored_by_overload_resolution(ctor))
            continue;
        OverloadCandidate one;
        one.function = ctor;
        one.type = ctor.type(*this);
        candidates.append(one);
    }
    return !entity_table[c].details().constructor_templates ||
           converting_specializations(a, c, candidates) ==
               AnalysisResult::WellFormed;
}

/* [over.match.best]: the conversion sequence to the type to of the best of the
   candidates for the argument a */
SemanticAnalysis::ConversionSequence SemanticAnalysis::chosen_conversion(
    const ExpressionMeaning &a, QualifiedType to,
    const OwnedArray<OverloadCandidate> &candidates)
{
    Sequence s;
    if (candidates.empty())
        return s;
    OwnedArray<ExpressionMeaning> arguments;
    arguments.append(a);
    size_t chosen = 0;
    bool none_viable = false;
    const SubstitutionMark mark = mark_substitution();
    substituting++;
    /* [over.best.ics]/4: no second user-defined conversion */
    const AnalysisResult r =
        best_viable_function(current_declaration, candidates, none_value,
                             arguments, chosen, none_viable, false);
    substituting--;
    if (none_viable)
        return s;
    if (r != AnalysisResult::WellFormed) {
        if (r != AnalysisResult::IllFormed || !undo_substitution(mark))
            return undecided();
        s.ambiguous = true;
    } else {
        /* [over.ics.user]/2: "The second standard conversion sequence
           converts the result of the user-defined conversion to the target
           type"; a constructor's is an identity */
        s = candidates[chosen].second;
        s.function = candidates[chosen].function;
    }
    const struct Type t = type_table[to.unqualified()];
    const bool reference = t.kind == Type::Kind::LvalueReference ||
                           t.kind == Type::Kind::RvalueReference;
    if (s.ambiguous || !entity_table[s.function].conversion_function) {
        s.target = QualifiedType::make(to.unqualified(), cv_none);
        s.reference = s.binds_rvalue = reference;
        s.rvalue_reference = t.kind == Type::Kind::RvalueReference;
        if (reference)
            s.target = t.operand;
    }
    s.kind = Sequence::Form::UserDefined;
    return s;
}

/* [over.ics.user]: a converted to the type to, for which no standard
   conversion sequence does; direct: in a direct-initialization, where
   explicit conversion functions are candidates too */
SemanticAnalysis::ConversionSequence
SemanticAnalysis::user_defined_conversion(const ExpressionMeaning &a,
                                          QualifiedType to, bool direct)
{
    const struct Type reference = type_table[to.unqualified()];
    const QualifiedType t = referenced_type(to);
    const struct Type target = type_table[t.unqualified()];
    OwnedArray<OverloadCandidate> candidates;
    if (!conversion_function_candidates(a, to, direct, candidates))
        return undecided();
    if (reference.kind == Type::Kind::LvalueReference) {
        /* [dcl.init.ref]/5.1.2: first a function that yields an lvalue the
           reference binds directly; /5.2: nothing else for one that is not
           to a const type */
        OwnedArray<OverloadCandidate> lvalues;
        for (const OverloadCandidate &c : candidates)
            if (!c.second.binds_rvalue)
                lvalues.append(c);
        const Sequence s = chosen_conversion(a, to, lvalues);
        if (s.kind != Sequence::Form::Bad ||
            target.kind == Type::Kind::Function || !t.cv().has(cv_const) ||
            t.cv().has(cv_volatile))
            return s;
    }
    if (target.kind == Type::Kind::ClassType &&
        !converting_constructor_candidates(a, class_of(target.entity),
                                           candidates))
        return undecided();
    return chosen_conversion(a, to, candidates);
}

} // namespace cplusplus
