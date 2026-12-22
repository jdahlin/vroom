/*
 * overload-resolution.cpp: [over.match] Overload resolution:
 * [over.match.viable] viable functions, [over.ics.scs] the conversion
 * sequences the subset has, [over.match.best] the best viable function.
 */
#include "overload-resolution.h"
#include "../class/access.h"
#include "../class/special-members.h"
#include "best-choice.h"
#include "../declaration/declarations.h"
#include "../template/templates.h"
#include <ranges>

namespace cplusplus::sema2
{

/* [over.match.viable]/2: "If there are m arguments in the list, all
   candidate functions having exactly m parameters are viable"; with an
   ellipsis, those of fewer (/2.2); those of more whose further
   parameters have default arguments (/2.3) */
bool OverloadResolution::viable_by_count(Function f) const
{
    ParameterList parameters = f.parameters();
    uint32_t count = parameters.size() + object_operand(f);
    if (arguments.size() <= count &&
        arguments.size() >= parameters.required() + object_operand(f))
        return true;
    return parameters.variadic() && count < arguments.size();
}

uint32_t OverloadResolution::object_operand(Function f) const
{
    if (operator_form && f.member_of() && !f.is_static_member())
        return 1;
    return 0;
}

Optional<Expression> OverloadResolution::object_of(Function f) const
{
    if (object_operand(f))
        return arguments[0];
    return object;
}

void OverloadResolution::consider(Function candidate)
{
    /* [over.match.funcs]/8: "A defaulted move special member function that
       is defined as deleted is excluded from the set of candidate functions
       in all contexts." */
    if (!candidate.is_ignored())
        candidates.append(candidate);
}

bool OverloadResolution::takes_the_arguments() const
{
    bool found = false;
    for (Function f : candidates)
        found = found || viable_by_count(f);
    return found;
}

Checked OverloadResolution::count_matches(
    Context &context, Location closing, uint32_t given,
    const ScratchFrame<SyntaxElement> &written, uint32_t required,
    uint32_t parameters, bool variadic, Optional<Function> declared)
{
    ModelInteger expected{.value = parameters, .is_signed = false};
    ModelInteger have{.value = given, .is_signed = false};
    Optional<Failed> failed;
    /* (an instantiation's call has no written arguments) */
    Location extra = closing;
    if (written.size() > parameters)
        extra = context.location(written[parameters]);
    ModelInteger least{.value = required, .is_signed = false};
    Optional<Name> single;
    if (declared && required == 1 && !given)
        single = (*declared->parameters().begin()).name;
    if (single && !variadic && required < parameters)
        failed = context.ill_formed(closing, "over.match.viable",
                                    "too few arguments to function call, at "
                                    "least argument '{}' must be specified",
                                    *single);
    else if (given < required && (variadic || required < parameters))
        failed = context.ill_formed(closing, "over.match.viable",
                                    "too few arguments to function call, "
                                    "expected at least {}, have {}",
                                    least, have);
    else if (given < required)
        failed = context.ill_formed(closing, "over.match.viable",
                                    "too few arguments to function call, "
                                    "expected {}, have {}",
                                    expected, have);
    else if (given > parameters && !variadic && required < parameters)
        failed = context.ill_formed(extra, "over.match.viable",
                                    "too many arguments to function call, "
                                    "expected at most {}, have {}",
                                    expected, have);
    else if (given > parameters && !variadic)
        failed = context.ill_formed(extra, "over.match.viable",
                                    "too many arguments to function call, "
                                    "expected {}, have {}",
                                    expected, have);
    if (!failed)
        return done;
    if (declared)
        context.note(declared->where(), "'{}' declared here", declared->name());
    return *failed;
}

void OverloadResolution::count_note(Function f)
{
    ParameterList parameters = f.parameters();
    ModelInteger have{.value = arguments.size() - object_operand(f),
                      .is_signed = false};
    const char *were = "were";
    if (arguments.size() == 1)
        were = "was";
    /* (one named parameter is named) */
    if (parameters.size() == 1 && !parameters.variadic()) {
        Parameter only = *parameters.begin();
        if (only.name && arguments.empty()) {
            context.note(f.where(),
                         "candidate {} not viable: requires single "
                         "argument '{}', but no arguments were provided",
                         candidate_kind(), *only.name);
            return;
        }
        if (only.name) {
            context.note(f.where(),
                         "candidate {} not viable: requires single "
                         "argument '{}', but {} arguments were provided",
                         candidate_kind(), *only.name, have);
            return;
        }
    }
    if (parameters.required() == 1 && parameters.size() > 1 &&
        !parameters.variadic() && arguments.empty()) {
        if (Optional<Name> only = (*parameters.begin()).name) {
            context.note(f.where(),
                         "candidate {} not viable: requires at least argument "
                         "'{}', but no arguments were provided",
                         candidate_kind(), *only);
            return;
        }
    }
    ModelInteger required{.value = parameters.size(), .is_signed = false};
    const char *at_least = "";
    uint32_t given = arguments.size() - object_operand(f);
    bool fewer = given < parameters.required();
    if (parameters.variadic() ||
        (fewer && parameters.required() < parameters.size()))
        at_least = "at least ";
    else if (parameters.required() < parameters.size())
        at_least = "at most ";
    if (fewer)
        required.value = parameters.required();
    const char *noun = "arguments";
    if (required.value == 1)
        noun = "argument";
    context.note(f.where(),
                 "candidate {} not viable: requires {}{} {}, but {} {} "
                 "provided",
                 candidate_kind(), at_least, required, noun, have, were);
}

void OverloadResolution::conversion_note(
    Function f, const ScratchFrame<ConversionSequence> &sequences, uint32_t row)
{
    uint32_t width = this->width();
    uint32_t i = 0;
    while (sequences[row * width + i].form != ConversionSequence::Form::Bad)
        i++;
    Optional<Expression> implied = object_of(f);
    if (implied && i == 0) {
        CvQualifiers missing = implied->type().qualifiers();
        CvQualifiers declared = f.object_qualifiers();
        missing.const_ = missing.const_ && !declared.const_;
        missing.volatile_ = missing.volatile_ && !declared.volatile_;
        if (!missing.any()) {
            const char *expected = "lvalue";
            if (f.ref_qualifier() == RefQualifier::Rvalue)
                expected = "rvalue";
            context.note(f.where(),
                         "candidate function not viable: expects an {} for "
                         "object argument",
                         expected);
            return;
        }
        context.note(f.where(),
                     "candidate function not viable: 'this' argument has "
                     "type '{}', but method is not marked {}",
                     implied->type(), cv_spelling(missing));
        return;
    }
    /* (of an operator, the argument among the operands; the ordinal is
       of the parameters) */
    uint32_t argument = i;
    uint32_t parameter_index = i - object_operand(f);
    if (object)
        argument--;
    if (object)
        parameter_index--;
    ParameterList::Iterator parameter =
        std::ranges::next(f.parameters().begin(), parameter_index);
    /* (an English ordinal, as clang's %ordinal) */
    uint32_t n = parameter_index + 1;
    const char *suffix = "th";
    if (n % 100 < 11 || n % 100 > 13) {
        if (n % 10 == 1)
            suffix = "st";
        else if (n % 10 == 2)
            suffix = "nd";
        else if (n % 10 == 3)
            suffix = "rd";
    }
    ModelInteger ordinal{.value = n, .is_signed = false};
    /* (clang: a reference to the argument's class less qualified than
       the argument) */
    Type from = arguments[argument].type();
    if (auto reference = (*parameter).type.as_reference()) {
        Type referred = reference->referred();
        CvQualifiers lost = from.qualifiers();
        lost.const_ = lost.const_ && !referred.qualifiers().const_;
        lost.volatile_ = lost.volatile_ && !referred.qualifiers().volatile_;
        if (lost.any() && referred.unqualified() == from.unqualified()) {
            context.note(f.where(),
                         "candidate {} not viable: {}{} argument ('{}') would "
                         "lose {} qualifier",
                         candidate_kind(), ordinal, suffix, from,
                         cv_spelling(lost));
            return;
        }
    }
    context.note(f.where(),
                 "candidate {} not viable: no known conversion from "
                 "'{}' to '{}' for {}{} argument",
                 candidate_kind(), arguments[argument].type(),
                 (*parameter).type, ordinal, suffix);
}

/* [expr.ass]/1: = and the compound assignment operators (clang names the
   operator when none is viable) */
bool is_assignment_operator(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Equal:
    case PreprocessingOpOrPunc::PlusEqual:
    case PreprocessingOpOrPunc::MinusEqual:
    case PreprocessingOpOrPunc::StarEqual:
    case PreprocessingOpOrPunc::SlashEqual:
    case PreprocessingOpOrPunc::PercentEqual:
    case PreprocessingOpOrPunc::CaretEqual:
    case PreprocessingOpOrPunc::AmpersandEqual:
    case PreprocessingOpOrPunc::BarEqual:
    case PreprocessingOpOrPunc::LessLessEqual:
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        return true;
    default:
        return false;
    }
}

Failed OverloadResolution::none_viable(
    const char *message, const ScratchFrame<ConversionSequence> &sequences)
{
    Optional<Failed> operator_failed;
    /* (clang: of an operator, its operands' types) */
    if (operator_form && arguments.size() == 2 &&
        is_assignment_operator(name.operator_token()))
        operator_failed = context.ill_formed(
            at, "over.match.oper", "no viable overloaded '{}'",
            preprocessing_op_or_punc_spelling(name.operator_token()));
    else if (operator_form && arguments.size() == 2)
        operator_failed = context.ill_formed(
            at, "over.match.oper",
            "invalid operands to binary expression ('{}' and '{}')",
            arguments[0].type(), arguments[1].type());
    else if (operator_form)
        operator_failed =
            context.ill_formed(at, "over.match.oper",
                               "invalid argument type '{}' to unary expression",
                               arguments[0].type());
    else
        operator_failed =
            context.ill_formed(at, "over.match.viable", message, name);
    Failed failed = *operator_failed;
    uint32_t row = 0;
    for (Function f : candidates) {
        if (!viable_by_count(f))
            count_note(f);
        else if (!sequences.empty())
            conversion_note(f, sequences, row++);
    }
    return failed;
}

bool OverloadResolution::has_sequences(
    const ScratchFrame<ConversionSequence> &sequences, uint32_t f) const
{
    uint32_t width = this->width();
    for (uint32_t i = 0; i < width; i++)
        if (sequences[f * width + i].form == ConversionSequence::Form::Bad)
            return false;
    return true;
}

/* [over.match.best]/2: "a viable function F1 is defined to be a better
   function than another viable function F2 if for all arguments i,
   ICSi(F1) is not a worse conversion sequence than ICSi(F2), and then
   (2.1) for some argument j, ICSj(F1) is a better conversion sequence
   than ICSj(F2)" (/2.2 and after order what the model has none of:
   user-defined conversions, templates, constraints, rewritten
   candidates) */
bool OverloadResolution::better(
    const ScratchFrame<ConversionSequence> &sequences, uint32_t f1, uint32_t f2)
{
    uint32_t width = this->width();
    bool some = false;
    for (uint32_t i = 0; i < width; i++) {
        int c = ranking.compare(sequences[f1 * width + i],
                                sequences[f2 * width + i]);
        if (c > 0)
            return false;
        if (c < 0)
            some = true;
    }
    if (some)
        return true;
    /* /2.4: "F1 is not a function template specialization and F2 is a
       function template specialization"; /2.5: "F1 and F2 are function
       template specializations, and the function template for F1 is more
       specialized than the template for F2 according to the partial
       ordering rules described in [temp.func.order]" */
    Optional<Template> t1 = template_of(viable(f1));
    Optional<Template> t2 = template_of(viable(f2));
    if (!t2)
        return false;
    if (!t1)
        return true;
    return TemplateRules(context).more_specialized(*t1, *t2, arguments.size());
}

/* clang's "candidate function", of a template's specialization with its
   arguments: "candidate function [with T = int]" */
void OverloadResolution::candidate_note(Function f)
{
    if (template_of(f)) {
        context.note(f.where(), "candidate {} [with {}]", candidate_kind(),
                     TemplateBindings{*f.specialization()});
        return;
    }
    context.note(f.where(), "candidate {}", candidate_kind());
}

/* the function template `f` is a specialization of, if it is one */
Optional<Template> OverloadResolution::template_of(Function f)
{
    auto specialization = f.specialization();
    if (!specialization ||
        specialization->of().templated() != DeclarationKind::Function)
        return none_value;
    return specialization->of();
}

uint32_t OverloadResolution::width() const
{
    if (object)
        return arguments.size() + 1;
    return arguments.size();
}

Failed OverloadResolution::object_not_bound(Function f)
{
    CvQualifiers missing = object->type().qualifiers();
    CvQualifiers declared = f.object_qualifiers();
    missing.const_ = missing.const_ && !declared.const_;
    missing.volatile_ = missing.volatile_ && !declared.volatile_;
    if (!missing.any()) {
        const char *category = "an rvalue";
        const char *takes = "non-const lvalue";
        if (f.ref_qualifier() == RefQualifier::Rvalue) {
            category = "an lvalue";
            takes = "rvalue";
        }
        Failed wrong = context.ill_formed(
            object->where(), "over.match.funcs",
            "'this' argument to member function '{}' is {}, but function has "
            "{} ref-qualifier",
            f.name(), category, takes);
        context.note(f.where(), "'{}' declared here", f.name());
        return wrong;
    }
    Failed failed = context.ill_formed(
        object->where(), "over.match.funcs",
        "'this' argument to member function '{}' has type '{}', but "
        "function is not marked {}",
        f.name(), object->type(), cv_spelling(missing));
    context.note(f.where(), "'{}' declared here", f.name());
    return failed;
}

/* [dcl.fct.def.delete]/2: "the program is ill-formed" when the best
   viable function is deleted ([over.match.best]/3 has chosen it); clang
   notes every candidate, the viable ones first */
Failed OverloadResolution::deleted_chosen(
    Function chosen, const ScratchFrame<ConversionSequence> &sequences)
{
    /* (a defaulted copy or move member: clang says which) */
    if (chosen.is_defaulted() && !chosen.parameters().empty())
        return SpecialMemberRules(context).deleted_used(at, chosen);
    if (chosen.is_constructor()) {
        Failed failed = context.ill_formed(
            at, "dcl.fct.def.delete", "call to deleted constructor of '{}'",
            Declaration(*chosen.object_class()));
        context.note(chosen.where(),
                     "'{}' has been explicitly marked deleted here", name);
        return failed;
    }
    const char *message = "call to deleted function '{}'";
    if (object)
        message = "call to deleted member function '{}'";
    Failed failed = context.ill_formed(at, "dcl.fct.def.delete", message, name);
    context.note(chosen.where(),
                 "candidate function has been explicitly deleted");
    uint32_t row = 0;
    for (Function f : candidates) {
        if (!viable_by_count(f))
            continue;
        bool converts = sequences.empty() || has_sequences(sequences, row);
        if (!(f == chosen) && converts)
            context.note(f.where(), "candidate function");
        row++;
    }
    row = 0;
    for (Function f : candidates) {
        if (!viable_by_count(f))
            continue;
        if (!sequences.empty() && !has_sequences(sequences, row))
            conversion_note(f, sequences, row);
        row++;
    }
    for (Function f : candidates)
        if (!viable_by_count(f))
            count_note(f);
    return failed;
}

Function OverloadResolution::viable(uint32_t row) const
{
    for (Function f : candidates)
        if (viable_by_count(f) && row-- == 0)
            return f;
    VBUG("a row past the viable functions");
}

/* [over.match.best]/2's order over the rows of viable functions */
struct ViableOrder {
    OverloadResolution &resolution;
    const ScratchFrame<ConversionSequence> &sequences;
    bool candidate(uint32_t f) const
    {
        return resolution.has_sequences(sequences, f);
    }
    Analysed<bool> better(uint32_t f1, uint32_t f2)
    {
        return resolution.better(sequences, f1, f2);
    }
};

Analysed<OverloadResolution::Taken> OverloadResolution::operands_taken()
{
    Taken taken = Taken::Not;
    for (Function f : candidates) {
        if (!viable_by_count(f))
            continue;
        bool viable = true;
        bool exact = true;
        uint32_t i = 0;
        for (Parameter parameter : f.parameters()) {
            if (i == arguments.size())
                break;
            auto sequence = ranking.implicit(arguments[i++], parameter.type);
            if (!sequence)
                return sequence.failure();
            viable = viable && sequence->form != ConversionSequence::Form::Bad;
            exact = exact && sequence->identity();
        }
        if (viable && exact)
            return Taken::AsWritten;
        if (viable)
            taken = Taken::Converted;
    }
    return taken;
}

/* [over.match.viable]/3: "for F to be a viable function, there shall
   exist for each argument an implicit conversion sequence
   ([over.best.ics]) that converts that argument to the corresponding
   parameter of F"; [over.ics.ellipsis]/1: an argument past the
   parameters is matched by the ellipsis.  One row of sequences per
   viable candidate */
Checked OverloadResolution::rank(ScratchFrame<ConversionSequence> &sequences)
{
    for (Function f : candidates) {
        if (!viable_by_count(f))
            continue;
        if (object)
            sequences.append(ranking.implicit_object(*object, f));
        uint32_t i = object_operand(f);
        if (i)
            sequences.append(ranking.implicit_object(arguments[0], f));
        for (Parameter parameter : f.parameters()) {
            /* (the rest are default arguments) */
            if (i == arguments.size())
                break;
            auto sequence = ranking.implicit(arguments[i++], parameter.type);
            if (!sequence)
                return sequence.failure();
            sequences.append(*sequence);
        }
        for (; i < arguments.size(); i++) {
            ConversionSequence ellipsis;
            ellipsis.form = ConversionSequence::Form::Ellipsis;
            sequences.append(ellipsis);
        }
    }
    return done;
}

Analysed<Function> OverloadResolution::best_viable_function(
    ScratchFrame<ConversionSequence> &sequences)
{
    auto chosen = best_operator(sequences);
    if (!chosen)
        return chosen.failure();
    return **chosen;
}

Analysed<Optional<Function>>
OverloadResolution::best_operator(ScratchFrame<ConversionSequence> &sequences)
{
    auto found = choose(sequences);
    if (!found || !*found)
        return found;
    Function chosen = **found;
    /* [impl.sema2]: what a defaulted member is was refused */
    if (chosen.is_refused())
        return context.refused_quietly();
    if (chosen.is_defaulted())
        if (Checked defined =
                SpecialMemberRules(context).define_defaulted(chosen);
            !defined)
            return defined.failure();
    if (chosen.inherited_from())
        if (Checked defined =
                SpecialMemberRules(context).define_inherited(chosen);
            !defined)
            return defined.failure();
    SpecialMemberRules(context).prepare_calls(chosen);
    /* [class.dtor]/15: the result object, a temporary, and the parameters
       are destroyed */
    if (!context.unevaluated) {
        AccessRules access(context);
        if (auto c = chosen.return_type().as_class())
            if (Checked checked = access.destructor_accessible(
                    at, *c, AccessRules::Destroyed::Temporary);
                !checked)
                return checked.failure();
        for (Parameter parameter : chosen.parameters())
            if (auto c = parameter.type.as_class())
                if (Checked checked = access.destructor_accessible(
                        at, *c, AccessRules::Destroyed::Variable);
                    !checked)
                    return checked.failure();
    }
    /* [basic.def.odr]/2: an unevaluated operand uses no definition (but
       the one constant evaluation runs) */
    /* ([dcl.spec.auto]/12: a deduced return type needs it all the same) */
    if (context.unevaluated && chosen.constexpr_kind() == ConstexprKind::None &&
        !chosen.has_undeduced_return())
        return found;
    /* [basic.def.odr]/7: a pure virtual function is not odr-used by a
       virtual call (one of a qualified-id defines it itself) */
    if (chosen.is_pure())
        return found;
    /* (an ill-formed definition is reported; the call is not, [impl.clang]) */
    if (Checked defined = TemplateRules(context).use(chosen);
        !defined && defined.failure().why != Failure::Diagnosed)
        return defined.failure();
    if (Checked deduced = DeclarationRules(context).return_deduced(at, chosen);
        !deduced)
        return deduced.failure();
    return found;
}

Analysed<bool> OverloadResolution::built_in_is_better(
    Function best, const ScratchFrame<ConversionSequence> &sequences)
{
    if ((*built_in_types)[0].is_void())
        return false;
    bool best_better = false;
    bool other_better = false;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        auto converted = ranking.implicit(arguments[i], (*built_in_types)[i]);
        if (!converted)
            return converted.failure();
        if (converted->form == ConversionSequence::Form::Bad)
            return false;
        int c = ranking.compare(sequences[i], *converted);
        best_better = best_better || c < 0;
        other_better = other_better || c > 0;
    }
    if (best_better && other_better)
        return context.not_yet(at, "over.match.oper",
                               "an operator ambiguous with a built-in one");
    if (best_better || other_better)
        return other_better;
    /* [over.match.oper]/3.3.4: a built-in candidate is not one that "has the
       same parameter-type-list as any non-member candidate that is not a
       function template specialization"; [over.match.best]/2.4: of
       another, the function that is no specialization is better */
    return static_cast<bool>(template_of(best));
}

Analysed<Optional<Function>>
OverloadResolution::choose(ScratchFrame<ConversionSequence> &sequences)
{
    /* [over.match]/3: with no viable function the call is ill-formed
       (clang: of member functions, "no matching member function ...") */
    const char *none_viable = "no matching function for call to '{}'";
    const char *ambiguous = "call to '{}' is ambiguous";
    if (object) {
        none_viable = "no matching member function for call to '{}'";
        ambiguous = "call to member function '{}' is ambiguous";
    }
    if (name.is_constructor()) {
        none_viable = "no matching constructor for initialization of '{}'";
        ambiguous = "call to constructor of '{}' is ambiguous";
    }
    uint32_t viable_count = 0;
    for (Function f : candidates)
        if (viable_by_count(f))
            viable_count++;
    /* (clang: a lone member function, by its argument count) */
    if (!viable_count && !operator_form && object && candidates.size() == 1 &&
        closing && written_arguments) {
        ParameterList parameters = candidates[0].parameters();
        if (Checked counted = count_matches(
                context, *closing, written_arguments->size(),
                *written_arguments, parameters.required(), parameters.size(),
                parameters.variadic(), candidates[0]);
            !counted)
            return counted.failure();
    }
    if (!viable_count && built_in_types)
        return Optional<Function>();
    if (!viable_count)
        return this->none_viable(none_viable, sequences);
    /* [over.match.best]/3: one viable function alone has no rival, by
       whatever conversions or ellipsis (initializing its parameters
       converts the arguments, [expr.call]/7, or finds there is no
       implicit conversion sequence, [over.match.viable]/3, and says
       why) */
    /* (of member functions, clang ranks a lone viable one among others,
       and reports why none is viable) */
    /* (an operator's are always ranked: a member's implied object is one
       of the operands) */
    if (viable_count == 1 && !operator_form &&
        (!object || candidates.size() == 1)) {
        Function only = viable(0);
        if (object && ranking.implicit_object(*object, only).form ==
                          ConversionSequence::Form::Bad)
            return object_not_bound(only);
        /* [over.ics.list]/6: an array from a list needs a conversion of each
           element, which initializing it (brace elision) would not ask for */
        uint32_t position = 0;
        for (Parameter declared_as : only.parameters()) {
            Type declared = declared_as.type;
            if (position == arguments.size())
                break;
            Expression argument = arguments[position++];
            Type parameter = declared;
            if (auto reference = declared.as_reference())
                parameter = reference->referred();
            if (argument.kind() != ExpressionKind::BracedList ||
                !parameter.as_array())
                continue;
            auto sequence = ranking.implicit(argument, declared);
            if (!sequence)
                return sequence.failure();
            if (sequence->form == ConversionSequence::Form::Bad)
                return context.ill_formed(at, "over.match.viable", none_viable,
                                          name);
        }
        if (only.is_deleted())
            return deleted_chosen(only, sequences);
        return Optional<Function>(only);
    }
    if (Checked ranked = rank(sequences); !ranked)
        return ranked.failure();
    /* [over.match.best]/3: "If there is exactly one viable function that
       is a better function than all other viable functions, then it is
       the one selected by overload resolution; otherwise the call is
       ill-formed" */
    ViableOrder order{.resolution = *this, .sequences = sequences};
    auto choice = best_choice(order, viable_count);
    if (!choice)
        return choice.failure();
    Optional<uint32_t> best = choice->best;
    if (!best && built_in_types)
        return Optional<Function>();
    if (!best)
        return this->none_viable(none_viable, sequences);
    bool unique = choice->unique;
    /* (chosen only when it is better than the built-in one) */
    if (unique && built_in_types) {
        uint32_t width = this->width();
        ScratchFrame<ConversionSequence> row(context.scratch);
        for (uint32_t i = 0; i < width; i++)
            row.append(sequences[*best * width + i]);
        auto other = built_in_is_better(viable(*best), row);
        if (!other)
            return other.failure();
        if (*other)
            return Optional<Function>();
    }
    if (unique && viable(*best).is_deleted())
        return deleted_chosen(viable(*best), sequences);
    if (unique) {
        /* the chosen row alone is kept, for initialization */
        uint32_t width = this->width();
        for (uint32_t i = 0; i < width; i++)
            sequences.set(i, sequences[*best * width + i]);
        sequences.truncate(width);
        return Optional<Function>(viable(*best));
    }
    /* (clang notes the candidates the best is not better than, itself
       among them) */
    Optional<Failed> ambiguity;
    if (operator_form && arguments.size() == 2)
        ambiguity = context.ill_formed(
            at, "over.match.best",
            "use of overloaded operator '{}' is ambiguous (with operand "
            "types '{}' and '{}')",
            preprocessing_op_or_punc_spelling(name.operator_token()),
            arguments[0].type(), arguments[1].type());
    else if (operator_form)
        ambiguity = context.ill_formed(
            at, "over.match.best",
            "use of overloaded operator '{}' is ambiguous (operand type "
            "'{}')",
            preprocessing_op_or_punc_spelling(name.operator_token()),
            arguments[0].type());
    else
        ambiguity = context.ill_formed(at, "over.match.best", ambiguous, name);
    Failed failed = *ambiguity;
    for (uint32_t f = 0; f < viable_count; f++)
        if (f == *best ||
            (has_sequences(sequences, f) && !better(sequences, *best, f)))
            candidate_note(viable(f));
    return failed;
}

} // namespace cplusplus::sema2
