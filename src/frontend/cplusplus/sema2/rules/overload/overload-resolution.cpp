/*
 * overload-resolution.cpp: [over.match] Overload resolution:
 * [over.match.viable] viable functions, [over.ics.scs] the conversion
 * sequences the subset has, [over.match.best] the best viable function.
 */
#include "../basic/written-type.h"
#include "overload-resolution.h"
#include "../basic/main-function.h"
#include "../class/access.h"
#include "../class/defaulted-comparison.h"
#include "../class/special-members.h"
#include "best-choice.h"
#include "enable-if.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../expression/decltype-operand.h"
#include "../template/templates.h"
#include "../declaration/placeholder-deduction.h"
#include "../basic/available.h"
#include <ranges>

namespace cplusplus::sema2
{

/* [over.match.viable]/2: "If there are m arguments in the list, all
   candidate functions having exactly m parameters are viable"; with an
   ellipsis, those of fewer (/2.2); those of more whose further
   parameters have default arguments (/2.3) */
bool OverloadResolution::viable_by_count(Function f) const
{
    if (!holds(f.satisfied().value_or(Satisfaction::Satisfied)))
        return false;
    ParameterList parameters = f.parameters();
    uint32_t given = arguments.size() + explicit_object(f);
    uint32_t count = parameters.size() + object_operand(f);
    if (given < count && context.within.aggregate_candidate) {
        auto s = f.specialization();
        if (s && s->of().index() == *context.within.aggregate_candidate) {
            ParameterList written =
                s->of().pattern()->as_function()->parameters();
            bool pack = false;
            for (Parameter parameter : written)
                pack = static_cast<bool>(parameter.type.as_pack_expansion());
            return pack && given + 1 >= written.size();
        }
    }
    if (given <= count && given >= parameters.required() + object_operand(f))
        return true;
    return parameters.variadic() && count < given;
}

uint32_t OverloadResolution::explicit_object(Function f) const
{
    if (object && f.has_explicit_object())
        return 1;
    return 0;
}

uint32_t OverloadResolution::object_operand(Function f) const
{
    /* (a static operator() or operator[] has one too, [over.match.funcs]/4) */
    bool on_object = f.is_called_on_object() || f.is_static_member();
    if (operator_form && on_object && !f.has_explicit_object())
        return 1;
    return 0;
}

Optional<Expression> OverloadResolution::object_of(const Candidate &c) const
{
    if (object_operand(c.function))
        return arguments[operand_of(c, 0)];
    return object;
}

bool OverloadResolution::takes_exactly(Function f) const
{
    ParameterList parameters = f.parameters();
    uint32_t i = object_operand(f);
    if (parameters.size() + i < arguments.size() ||
        parameters.required() + i > arguments.size() || f.is_ignored() ||
        f.has_explicit_object() || f.trailing_requires_clause() ||
        EnableIfRules::has_conditions(f))
        return false;
    auto implied = object_of({.function = f});
    if (implied && f.is_called_on_object() &&
        (!implied->is_lvalue() || f.ref_qualifier() != RefQualifier::None ||
         !(implied->type().qualifiers() == f.object_qualifiers()) ||
         implied->type().as_class() != f.object_class()))
        return false;
    for (Parameter parameter : parameters) {
        if (i == arguments.size())
            break;
        Expression argument = arguments[i++];
        if (argument.kind() == ExpressionKind::BracedList)
            return false;
        Type type = parameter.type;
        if (auto reference = type.as_reference()) {
            if (reference->referred() != argument.type() ||
                reference->is_lvalue() != argument.is_lvalue())
                return false;
        } else if (argument.type().as_array() ||
                   type.unqualified() != argument.type().unqualified()) {
            return false;
        }
    }
    return true;
}

void OverloadResolution::consider(Function candidate,
                                  Optional<Declaration> introduction)
{
    if (objectless && candidate.is_called_on_object())
        return;
    consider(Candidate{.function = candidate, .introduction = introduction});
}

void OverloadResolution::consider(Candidate candidate)
{
    /* [over.match.funcs]/8: "A defaulted move special member function that
       is defined as deleted is excluded from the set of candidate functions
       in all contexts." */
    if (!candidate.function.is_ignored())
        candidates.append(candidate);
}

Checked OverloadResolution::count_matches(
    Context &context, Location closing, uint32_t given,
    const ScratchFrame<SyntaxElement> &written, uint32_t required,
    uint32_t parameters, bool variadic, Optional<Function> declared)
{
    ModelInteger expected{.value = parameters, .is_signed = false};
    ModelInteger have{.value = given, .is_signed = false};
    Optional<Failed> failed;
    /* (an instantiation's arguments have no syntax) */
    Location extra = closing;
    if (written.size() > parameters)
        extra = context.location(written[parameters]);
    ModelInteger least{.value = required, .is_signed = false};
    Optional<Name> single;
    if (declared && required == 1 && given == 0)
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
    if (!holds(f.satisfied().value_or(Satisfaction::Satisfied))) {
        context.note(f.where(),
                     "candidate {} not viable: constraints not satisfied",
                     candidate_kind());
        return;
    }
    ParameterList parameters = f.parameters();
    ModelInteger have{.value = arguments.size() - object_operand(f),
                      .is_signed = false};
    const char *were = "were";
    if (arguments.size() == 1)
        were = "was";
    /* (one named parameter is named) */
    uint32_t before = explicit_object(f);
    if (parameters.size() == 1 && !parameters.variadic() && !before) {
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
    if (parameters.required() == 1 && parameters.size() > 1 && !before &&
        !parameters.variadic() && arguments.empty()) {
        if (Optional<Name> only = (*parameters.begin()).name) {
            context.note(f.where(),
                         "candidate {} not viable: requires at least argument "
                         "'{}', but no arguments were provided",
                         candidate_kind(), *only);
            return;
        }
    }
    ModelInteger required{.value = parameters.size() - before,
                          .is_signed = false};
    const char *at_least = "";
    uint32_t given = arguments.size() - object_operand(f) + before;
    bool fewer = given < parameters.required();
    if (parameters.variadic() ||
        (fewer && parameters.required() < parameters.size()))
        at_least = "at least ";
    else if (parameters.required() < parameters.size())
        at_least = "at most ";
    if (fewer)
        required.value = parameters.required() - before;
    const char *noun = "arguments";
    if (required.value == 1)
        noun = "argument";
    context.note(f.where(),
                 "candidate {} not viable: requires {}{} {}, but {} {} "
                 "provided",
                 candidate_kind(), at_least, required, noun, have, were);
}

/* "address space '1'", "generic address space" */
static void append_space(Context &context, DiagnosticText &out, uint8_t space)
{
    if (space)
        context.format(out, "address space '{}'", space - 1);
    else
        out.append("generic address space");
}

/* [ext:clang_address_space]: ... of an argument in an address space the
   parameter, a reference or a pointer, is not to; false: it is */
bool OverloadResolution::address_space_note(const Candidate &c, Type parameter,
                                            Type from, ModelInteger ordinal,
                                            const char *suffix)
{
    auto reference = parameter.as_reference();
    auto pointer = parameter.as_pointer();
    auto pointed = from.as_pointer();
    uint8_t here = 0;
    uint8_t there = 0;
    if (reference) {
        here = from.qualifiers().space;
        there = reference->referred().qualifiers().space;
    } else if (pointer && pointed) {
        here = pointed->pointee().qualifiers().space;
        there = pointer->pointee().qualifiers().space;
    }
    if (here == there)
        return false;
    DiagnosticText from_space;
    DiagnosticText to_space;
    append_space(context, from_space, here);
    append_space(context, to_space, there);
    if (pointer) {
        context.note(c.function.where(),
                     "candidate {} not viable: cannot pass pointer to {} as a "
                     "pointer to {} in {}{} argument",
                     candidate_kind(), from_space.text(), to_space.text(),
                     ordinal, suffix);
        return true;
    }
    context.note(c.function.where(),
                 "candidate {} not viable: cannot bind reference in {} to "
                 "object in {} in {}{} argument",
                 candidate_kind(), from_space.text(), to_space.text(), ordinal,
                 suffix);
    return true;
}

void OverloadResolution::conversion_note(const Candidate &c,
                                         const Attempt &attempt, uint32_t row)
{
    Function f = c.function;
    uint32_t width = this->width();
    uint32_t i = 0;
    while (attempt.sequences[row * width + operand_of(c, i)].form !=
           ConversionSequence::Form::Bad)
        i++;
    Optional<Expression> implied = object_of(c);
    uint32_t before = explicit_object(f);
    if (implied && i == 0 && !before) {
        CvQualifiers missing = implied->type().qualifiers();
        CvQualifiers declared = f.object_qualifiers();
        missing.const_ = missing.const_ && !declared.const_;
        missing.volatile_ = missing.volatile_ && !declared.volatile_;
        if (missing.space != declared.space) {
            context.note(f.where(),
                         "candidate function not viable: 'this' object is in "
                         "address space '{}', but method expects object in "
                         "generic address space",
                         missing.space - 1);
            return;
        }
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
    uint32_t argument = operand_of(c, i);
    uint32_t parameter_index = i - object_operand(f);
    if (object && !before)
        parameter_index--;
    Optional<Expression> given = object;
    if (object && argument)
        given = arguments[argument - 1];
    else if (!object)
        given = arguments[argument];
    ParameterList::Iterator parameter =
        std::ranges::next(f.parameters().begin(), parameter_index);
    /* (an English ordinal, as clang's %ordinal) */
    if (before && !parameter_index) {
        context.note(f.where(),
                     "candidate {} not viable: no known conversion from '{}' "
                     "to '{}' for object argument",
                     candidate_kind(), given->type(), (*parameter).type);
        return;
    }
    uint32_t n = parameter_index + 1 - before;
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
    Type from = given->type();
    if (address_space_note(c, (*parameter).type, from, ordinal, suffix))
        return;
    if (auto reference = (*parameter).type.as_reference()) {
        Type referred = reference->referred();
        CvQualifiers lost = from.qualifiers();
        lost.const_ = lost.const_ && !referred.qualifiers().const_;
        lost.volatile_ = lost.volatile_ && !referred.qualifiers().volatile_;
        if (lost.any() &&
            context.unqualified(referred) == context.unqualified(from)) {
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
                 candidate_kind(), from, (*parameter).type, ordinal, suffix);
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

/* an operator function's operator as the expression writes it */
static const char *operator_symbol(Name name)
{
    if (name == Name::operator_co_await())
        return "co_await";
    if (name.operator_token() == PreprocessingOpOrPunc::LeftBracket)
        return "[]";
    return preprocessing_op_or_punc_spelling(name.operator_token());
}

/* prefix-fact.h: the outcome depends on the candidate, and on the
   using-declaration that brought it */
void OverloadResolution::tell_used(const Candidate &c) const
{
    context.uses(c.function);
    if (c.introduction)
        context.uses(*c.introduction);
}

Failed OverloadResolution::none_viable(const char *message,
                                       const Attempt &attempt)
{
    context.none_chosen();
    Optional<Failed> operator_failed;
    /* (clang: of an operator, its operands' types) */
    if (operator_form &&
        name.operator_token() == PreprocessingOpOrPunc::PlusPlus)
        operator_failed = context.ill_formed(
            at, "expr.pre.incr", "cannot increment value of type '{}'",
            arguments[0].type());
    else if (operator_form &&
             name.operator_token() == PreprocessingOpOrPunc::MinusMinus)
        operator_failed = context.ill_formed(
            at, "expr.pre.incr", "cannot decrement value of type '{}'",
            arguments[0].type());
    else if (operator_form && arguments.size() == 2 &&
             is_assignment_operator(name.operator_token()))
        operator_failed = context.ill_formed(
            at, "over.match.oper", "no viable overloaded '{}'",
            preprocessing_op_or_punc_spelling(name.operator_token()));
    else if (operator_form && arguments.size() == 2)
        operator_failed = context.ill_formed(
            at, "over.match.oper",
            "invalid operands to binary expression ('{}' and '{}')",
            arguments[0].type(), arguments[1].type());
    else if (operator_form &&
             name.operator_token() == PreprocessingOpOrPunc::Star)
        operator_failed = context.ill_formed(
            at, "expr.unary.op",
            "indirection requires pointer operand ('{}' invalid)",
            arguments[0].type());
    else if (operator_form)
        operator_failed =
            context.ill_formed(at, "over.match.oper",
                               "invalid argument type '{}' to unary expression",
                               arguments[0].type());
    else if (object && name.is_operator() &&
             name.operator_token() == PreprocessingOpOrPunc::LeftParenthesis)
        operator_failed = context.ill_formed(
            at, "over.call.object",
            "no matching function for call to object of type '{}'",
            object->type());
    else if (object && name.is_operator() &&
             name.operator_token() == PreprocessingOpOrPunc::LeftBracket)
        operator_failed = context.ill_formed(
            at, "over.sub", "no viable overloaded operator[] for type '{}'",
            object->type());
    else if (name.is_constructor() && !candidates.empty() &&
             candidates[0].function.object_class() && context.initialized &&
             context.initialized->cast_from &&
             context.initialized->class_ ==
                 *candidates[0].function.object_class())
        operator_failed = context.ill_formed(
            at, "expr.static.cast",
            "no matching conversion for {} from '{}' to {}",
            context.initialized->cast, *context.initialized->cast_from,
            WrittenType(context, context.initialized->class_).text());
    else if (name.is_constructor() && !candidates.empty() &&
             candidates[0].function.object_class())
        operator_failed = context.ill_formed(
            at, "over.match.viable",
            "no matching constructor for initialization of {}",
            WrittenType(context, *candidates[0].function.object_class())
                .text());
    else
        operator_failed =
            context.ill_formed(at, "over.match.viable", message, name);
    Failed failed = *operator_failed;
    uint32_t row = 0;
    for (uint32_t i = 0; i < candidates.size(); i++) {
        Candidate c = candidates[i];
        if (row == attempt.size() || attempt.rows.candidates[row] != i) {
            count_note(c.function);
            continue;
        }
        if (c.disabled)
            disabled_note(c);
        else if (!attempt.sequences.empty())
            conversion_note(c, attempt, row);
        row++;
    }
    return failed;
}

bool OverloadResolution::has_sequences(const Attempt &attempt, uint32_t f) const
{
    uint32_t width = this->width();
    for (uint32_t i = 0; i < width; i++)
        if (attempt.sequences[f * width + i].form ==
            ConversionSequence::Form::Bad)
            return false;
    return !conditional || !candidate_at(attempt, f).disabled;
}

bool OverloadResolution::better(const Attempt &attempt, uint32_t f1,
                                uint32_t f2)
{
    uint32_t width = this->width();
    BetterFunction order(context, arguments.size(), object.has_value());
    for (uint32_t i = 0; i < width; i++)
        order.argument(attempt.sequences[f1 * width + i],
                       attempt.sequences[f2 * width + i]);
    return order.better(candidate_at(attempt, f1), candidate_at(attempt, f2));
}

/* [impl.clang]: "ISO C++20 considers use of overloaded operator '==' (with
   operand types 'A' and 'B') to be ambiguous despite there being a unique
   best viable function" */
void OverloadResolution::warn_ambiguous_reversed(uint32_t best,
                                                 const Attempt &attempt)
{
    Candidate chosen_one = candidate_at(attempt, best);
    if (chosen_one.reversed)
        return;
    uint32_t width = this->width();
    for (uint32_t row = 0; row < attempt.size(); row++) {
        Candidate other = candidate_at(attempt, row);
        if (!other.reversed || !has_sequences(attempt, row) ||
            !BetterFunction::same_parameters(other.function,
                                             chosen_one.function))
            continue;
        bool better_somewhere = false;
        for (uint32_t i = 0; i < width; i++)
            better_somewhere =
                better_somewhere ||
                ranking.compare(attempt.sequences[row * width + i],
                                attempt.sequences[best * width + i]) < 0;
        if (!better_somewhere)
            continue;
        const char *which = "";
        if (other.function == chosen_one.function)
            which = " with non-reversed arguments";
        context.extension_warning(
            at, "ambiguous-reversed-operator",
            "ISO C++20 considers use of overloaded operator '{}' (with "
            "operand types '{}' and '{}') to be ambiguous despite there "
            "being a unique best viable function{}",
            preprocessing_op_or_punc_spelling(name.operator_token()),
            arguments[0].type(), arguments[1].type(), which);
        return;
    }
}

void OverloadResolution::disabled_note(const Candidate &c)
{
    context.note(c.function.where(), "candidate disabled: {}", *c.disabled);
}

/* clang's "candidate function", of a template's specialization with its
   arguments: "candidate function [with T = int]" */
void OverloadResolution::candidate_note(Function f)
{
    if (BetterFunction::template_of(f)) {
        /* (an inherited constructor is its base's) */
        if (f.is_constructor())
            f = f.original_constructor();
        context.note(f.where(), "candidate {} [with {}]", candidate_kind(),
                     TemplateBindings{*f.specialization()});
        return;
    }
    context.note(f.where(), "candidate {}", candidate_kind());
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
    if (missing.space != declared.space)
        return context.ill_formed(
            object->where(), "ext:clang_address_space",
            "cannot initialize object parameter of type '{}' with an "
            "expression of type '{}'",
            Type::of_class(*Declaration(f).scope().owner()->as_class())
                .qualified(declared),
            object->type());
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
Failed OverloadResolution::deleted_chosen(Function chosen,
                                          const Attempt &attempt)
{
    context.deleted_chosen();
    /* (a defaulted copy or move member: clang says which) */
    if (chosen.is_defaulted() && SpecialMemberRules::is_copy_member(chosen))
        return SpecialMemberRules(context).deleted_used(at, chosen);
    /* (a defaulted comparison) */
    if (chosen.is_defaulted() && chosen.object_class() &&
        ComparisonRules::is_comparison(chosen.name())) {
        Type compared = (*chosen.parameters().begin()).type;
        compared = compared.without_reference();
        Failed failed = context.ill_formed(
            at, "class.compare.default",
            "object of type '{}' cannot be compared because its '{}' is "
            "implicitly deleted",
            compared.unqualified(), chosen.name());
        context.note(chosen.where(), "explicitly defaulted function was "
                                     "implicitly deleted here");
        return failed;
    }
    if (chosen.is_constructor()) {
        Class of = *chosen.object_class();
        const auto &object_made = context.initialized;
        Failed failed{Failure::Diagnosed};
        if (object_made && object_made->cast_from && object_made->class_ == of)
            failed = context.ill_formed(
                at, "expr.static.cast",
                "{} from '{}' to '{}' uses deleted function{}",
                object_made->cast, *object_made->cast_from, Type::of_class(of),
                context.deleted_text(chosen));
        else
            failed = context.ill_formed(
                at, "dcl.fct.def.delete", "call to deleted constructor of {}{}",
                WrittenType(context, of).text(), context.deleted_text(chosen));
        context.note(chosen.where(),
                     "'{}' has been explicitly marked deleted here", name);
        return failed;
    }
    bool called_object =
        object && name.is_operator() &&
        name.operator_token() == PreprocessingOpOrPunc::LeftParenthesis;
    /* (an operator that only a member function can be) */
    bool of_object =
        object && name.is_operator() &&
        (name.operator_token() == PreprocessingOpOrPunc::LeftBracket ||
         name.operator_token() == PreprocessingOpOrPunc::Arrow);
    /* (clang's words of a member function that is the only one named) */
    if (chosen.object_class() && candidates.size() == 1 &&
        !chosen.specialization() && !operator_form && !called_object &&
        !of_object) {
        Failed failed = context.ill_formed(
            at, "dcl.fct.def.delete", "attempt to use a deleted function{}",
            context.deleted_text(chosen));
        context.note(chosen.where(),
                     "'{}' has been explicitly marked deleted here",
                     chosen.name());
        return failed;
    }
    const char *message = "call to deleted function '{}'{}";
    if (object)
        message = "call to deleted member function '{}'{}";
    Optional<Failed> stated;
    if (operator_form || of_object)
        stated = context.ill_formed(
            at, "dcl.fct.def.delete",
            "overload resolution selected deleted operator '{}'{}",
            operator_symbol(chosen.name()), context.deleted_text(chosen));
    else if (called_object)
        stated = context.ill_formed(
            at, "dcl.fct.def.delete",
            "call to deleted function call operator in type '{}'{}",
            object->type(), context.deleted_text(chosen));
    else
        stated = context.ill_formed(at, "dcl.fct.def.delete", message, name,
                                    context.deleted_text(chosen));
    Failed failed = *stated;
    context.note(chosen.where(),
                 "candidate function has been explicitly deleted");
    /* (clang reports the use of the function too) */
    if (called_object && !operator_form) {
        context.ill_formed(at, "dcl.fct.def.delete",
                           "attempt to use a deleted function{}",
                           context.deleted_text(chosen));
        context.note(chosen.where(),
                     "'{}' has been explicitly marked deleted here", name);
        return failed;
    }
    for (uint32_t row = 0; row < attempt.size(); row++) {
        Candidate c = candidate_at(attempt, row);
        bool converts = !c.disabled && (attempt.sequences.empty() ||
                                        has_sequences(attempt, row));
        if (!(c.function == chosen) && converts)
            context.note(c.function.where(), "candidate function");
    }
    for (uint32_t row = 0; row < attempt.size(); row++) {
        Candidate c = candidate_at(attempt, row);
        if (c.disabled)
            disabled_note(c);
        else if (!attempt.sequences.empty() && !has_sequences(attempt, row))
            conversion_note(c, attempt, row);
    }
    for (Candidate c : candidates)
        if (!viable_by_count(c.function))
            count_note(c.function);
    return failed;
}

/* [over.match.viable]/3: "for a function to be viable, if it has
   associated constraints ([temp.constr.decl]), those constraints shall be
   satisfied": asked of those with a parameter for each argument, whose
   answer viable_by_count() reads */
Checked OverloadResolution::check_constraints()
{
    for (Candidate c : candidates)
        if (viable_by_count(c.function) &&
            c.function.trailing_requires_clause())
            if (auto known = TemplateRules(context).satisfies(c.function, at);
                !known)
                return known.failure();
    return done;
}

Checked OverloadResolution::eligible(ScratchFrame<uint32_t> &rows)
{
    if (Checked checked = check_constraints(); !checked)
        return checked;
    for (uint32_t i = 0; i < candidates.size(); i++)
        if (viable_by_count(candidates[i].function))
            rows.append(i);
    return done;
}

/* [over.match.best]/2's order over the rows of viable functions */
struct ViableOrder {
    OverloadResolution &resolution;
    const OverloadResolution::Attempt &attempt;
    bool candidate(uint32_t f) const
    {
        return resolution.has_sequences(attempt, f);
    }
    Analysed<bool> better(uint32_t f1, uint32_t f2)
    {
        return resolution.better(attempt, f1, f2);
    }
};

Analysed<OverloadResolution::Taken> OverloadResolution::operands_taken()
{
    Taken taken = Taken::Not;
    Rows rows(*this);
    if (!rows.found)
        return rows.found.failure();
    for (uint32_t candidate : rows.candidates) {
        Function f = candidates[candidate].function;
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
Checked OverloadResolution::rank(Attempt &attempt)
{
    if (attempt.ranked)
        return done;
    for (uint32_t row = 0; row < attempt.size(); row++) {
        Candidate c = candidate_at(attempt, row);
        if (Checked appended = append_sequences(c, attempt.sequences);
            !appended)
            return appended;
        conditional = conditional || EnableIfRules::has_conditions(c.function);
    }
    attempt.ranked = true;
    if (conditional)
        return check_conditions(attempt);
    return done;
}

Checked OverloadResolution::check_conditions(const Attempt &attempt)
{
    for (uint32_t row = 0; row < attempt.size(); row++) {
        Candidate c = candidate_at(attempt, row);
        if (!has_sequences(attempt, row) ||
            !EnableIfRules::has_conditions(c.function))
            continue;
        ScratchFrame<Expression> given(context.scratch);
        for (uint32_t k = object_operand(c.function); k < arguments.size(); k++)
            given.append(arguments[operand_of(c, k)]);
        auto failed = EnableIfRules(context).unsatisfied(at, c.function, given);
        if (!failed)
            return failed.failure();
        if (*failed) {
            c.disabled = *(*failed)->message;
            candidates.set(attempt.rows.candidates[row], c);
        }
    }
    return done;
}

Analysed<Function> OverloadResolution::best_viable_function(Attempt &attempt)
{
    auto chosen = best_operator(attempt);
    if (!chosen)
        return chosen.failure();
    return **chosen;
}

Analysed<bool> OverloadResolution::any_viable(Attempt &attempt)
{
    if (!attempt.rows.found)
        return attempt.rows.found.failure();
    if (Checked ranked = rank(attempt); !ranked)
        return ranked.failure();
    for (uint32_t row = 0; row < attempt.size(); row++)
        if (has_sequences(attempt, row))
            return true;
    return false;
}

/* [impl.clang]: a specialization a call instantiates at once, for its return
   type or its value; another is at the end of the translation unit */
static bool defined_where_named(Function f)
{
    return f.declared_return_type().has_placeholder() ||
           f.constexpr_kind() != ConstexprKind::None;
}

Analysed<Optional<Function>> OverloadResolution::best_operator(Attempt &attempt)
{
    auto found = choose(attempt);
    if (!found || !*found)
        return found;
    Function chosen = **found;
    /* [impl.sema2]: what a defaulted member is was refused */
    if (chosen.is_refused())
        return context.refused_quietly();
    /* ([impl.clang]: an operator template is warned of, then its
       specialization) */
    if (auto made = chosen.specialization(); operator_form && made)
        if (auto pattern = made->of().pattern())
            if (Checked usable = available(context, at, *pattern); !usable)
                return usable.failure();
    if (Checked usable = available(context, at, chosen); !usable)
        return usable.failure();
    if (chosen.is_main())
        MainFunction(context).used(at);
    /* (a comparison's body is defined with its class) */
    if (SpecialMemberRules::is_copy_member(chosen) && chosen.is_defaulted())
        if (Checked defined =
                SpecialMemberRules(context).define_defaulted(chosen);
            !defined) {
            /* (the error is at the member: where it is needed said) */
            if (chosen.copies_atomic_class())
                SpecialMemberRules(context).note_first_required(at, chosen);
            return defined.failure();
        }
    if (chosen.inherited_from())
        if (Checked defined =
                SpecialMemberRules(context).define_inherited(chosen);
            !defined)
            return defined.failure();
    SpecialMemberRules(context).prepare_calls(chosen);
    if (Checked checked = call_result(context, {.type = chosen.return_type(),
                                                .at = at,
                                                .incomplete_at = at,
                                                .chosen = chosen});
        !checked)
        return checked.failure();
    /* [class.dtor]/15: the parameters are destroyed */
    if (context.within.unevaluated == context.within.requirement_unevaluated) {
        AccessRules access(context);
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
    if (context.within.unevaluated &&
        chosen.constexpr_kind() == ConstexprKind::None &&
        !chosen.has_undeduced_return())
        return found;
    /* [basic.def.odr]/7: a pure virtual function is not odr-used by a
       virtual call (one of a qualified-id defines it itself) */
    if (chosen.is_pure())
        return found;
    /* (one that a call may be the argument of: the call's to decide) */
    if (!chosen.has_undeduced_return() &&
        ExpressionRules::is_library_identity(context, chosen))
        return found;
    bool first = chosen.instantiation() == Instantiation::NotBegun;
    /* (an ill-formed definition is reported; the call is not, [impl.clang]) */
    if (Checked defined = TemplateRules(context).use_called(chosen, at);
        !defined && defined.failure().why != Failure::Diagnosed)
        return defined.failure();
    if (Checked deduced = PlaceholderRules(context).return_deduced(at, chosen);
        !deduced)
        return deduced.failure();
    /* (one defined for its return type alone gets no symbol) */
    if (context.within.unevaluated)
        return found;
    auto of = chosen.object_class();
    auto in = context.enclosing_function();
    bool in_deferred = in &&
                       (in->specialization() || in->instantiated_from()) &&
                       !defined_where_named(*in);
    if (first && of && of->is_closure() && chosen.specialization() &&
        defined_where_named(chosen) && !in_deferred)
        context.named_early.append({.closure = of->index(), .at = at});
    /* ... and clang names the closures among the arguments of a
       specialization it defines at once when it does */
    if (first && defined_where_named(chosen) && !in_deferred) {
        if (of && of->specialization())
            name_closures_early(*of->specialization());
        if (chosen.specialization())
            name_closures_early(*chosen.specialization());
    }
    return found;
}

void OverloadResolution::name_closures_early(Specialization of)
{
    for (uint32_t i = 0; i < of.argument_count(); i++)
        name_closures_early(of.argument(i));
}

void OverloadResolution::name_closures_early(TemplateArgument argument)
{
    if (argument.kind == TemplateArgumentKind::Pack) {
        for (TemplateArgument element : context.elements(argument).arguments())
            name_closures_early(element);
    } else if (argument.kind == TemplateArgumentKind::Type) {
        auto named = context.bound_type(argument.type).as_class();
        if (named && named->is_closure())
            context.named_early.append({.closure = named->index(), .at = at});
    }
}

Analysed<OverloadResolution::BuiltIn>
OverloadResolution::built_in_against(const Attempt &attempt, uint32_t row)
{
    if ((*built_in_types)[0].is_void())
        return BuiltIn::Worse;
    bool best_better = false;
    bool other_better = false;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        auto converted = ranking.implicit(arguments[i], (*built_in_types)[i]);
        if (!converted)
            return converted.failure();
        if (converted->form == ConversionSequence::Form::Bad)
            return BuiltIn::Worse;
        int c =
            ranking.compare(attempt.sequences[row * width() + i], *converted);
        best_better = best_better || c < 0;
        other_better = other_better || c > 0;
    }
    if (best_better && other_better)
        return BuiltIn::Ambiguous;
    if (best_better)
        return BuiltIn::Worse;
    if (other_better)
        return BuiltIn::Better;
    /* [over.match.oper]/3.3.4: a built-in candidate is not one that "has the
       same parameter-type-list as any non-member candidate that is not a
       function template specialization"; [over.match.best]/2.4: of
       another, the function that is no specialization is better */
    if (BetterFunction::template_of(candidate_at(attempt, row).function))
        return BuiltIn::Better;
    return BuiltIn::Worse;
}

bool OverloadResolution::takes(Type parameter, Optional<Class> c)
{
    if (!c)
        return false;
    if (auto reference = parameter.as_reference())
        parameter = reference->referred();
    return parameter.as_class() == c;
}

/* [over.best.ics]/4: "the second phase of [over.match.list] when the
   initializer list has exactly one element that is itself an initializer
   list, and the target is the first parameter of a constructor of class `X`,
   and the conversion is to `X` or reference to *cv* `X`," "user-defined
   conversion sequences are not considered."  (Each list of a nest would
   else be tried twice, as a constructor's argument and as a copy's) */
Analysed<ConversionSequence>
OverloadResolution::to_parameter(Expression argument, Type parameter,
                                 bool first)
{
    Restore<bool> considered(ranking.user_defined,
                             converts_by_user &&
                                 !(first && takes(parameter, listed)));
    Restore<bool> with_explicit(ranking.explicit_too,
                                first && takes(parameter, direct_copy));
    return ranking.implicit(argument, parameter);
}

Checked OverloadResolution::append_sequences(
    const Candidate &c, ScratchFrame<ConversionSequence> &sequences)
{
    JudgedCandidate judged(context, c.function);
    Function f = c.function;
    uint32_t before = explicit_object(f);
    uint32_t end = sequences.size() + width();
    bool viable = true;
    if (object && !before) {
        auto sequence = ranking.implicit_object(*object, f, c.introduction);
        sequences.append(sequence);
        viable = sequence.form != ConversionSequence::Form::Bad;
    }
    uint32_t row = sequences.size();
    uint32_t i = object_operand(f);
    if (i) {
        auto sequence = ranking.implicit_object(arguments[operand_of(c, 0)], f,
                                                c.introduction);
        sequences.append(sequence);
        viable = sequence.form != ConversionSequence::Form::Bad;
    }
    /* ([impl.clang]: the first argument without a sequence decides; the
       others' types are not completed for it) */
    for (Parameter parameter : f.parameters()) {
        /* (the rest are default arguments) */
        if (!viable || (!before && i == arguments.size()))
            break;
        Optional<Expression> given = object;
        if (!before)
            given = arguments[operand_of(c, i++)];
        before = 0;
        auto sequence = to_parameter(*given, parameter.type, i == 1);
        if (!sequence)
            return sequence.failure();
        sequences.append(*sequence);
        viable = sequence->form != ConversionSequence::Form::Bad;
    }
    ConversionSequence rest;
    if (viable)
        rest.form = ConversionSequence::Form::Ellipsis;
    while (sequences.size() < end)
        sequences.append(rest);
    /* (in the order of the operands, as every other row) */
    if (c.reversed) {
        ConversionSequence first = sequences[row];
        sequences.set(row, sequences[row + 1]);
        sequences.set(row + 1, first);
    }
    return done;
}

/* `failed`, the error of no viable candidate, with clang's errors of an
   assignment that a candidate's constraint asked about */
Failed OverloadResolution::unexplained(Failed failed)
{
    bool assignment = failures.any_deduction();
    for (Candidate c : candidates)
        assignment = assignment || c.function.satisfied() ==
                                       Satisfaction::UnsatisfiedByAssignment;
    if (!assignment || context.is_trapping())
        return failed;
    TemplateRules(context).explain_assignments(failures.first_assignment());
    return failed;
}

Analysed<Optional<Function>> OverloadResolution::choose(Attempt &attempt)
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
    if (of_guides) {
        none_viable = "no viable constructor or deduction guide for deduction "
                      "of template arguments of '{}'";
        ambiguous = "ambiguous deduction for template arguments of '{}'";
    }
    if (!attempt.rows.found)
        return attempt.rows.found.failure();
    uint32_t viable_count = attempt.size();
    if (failures.any_on_diagnosed())
        return unexplained(this->none_viable(none_viable, attempt));
    if (!viable_count && !of_guides && !name.is_constructor() &&
        !name.is_operator() && candidates.size() == 1 &&
        !holds(candidates[0].function.satisfied().value_or(
            Satisfaction::Satisfied)))
        return unexplained(
            ExpressionRules(context).unsatisfied(at, candidates[0].function));
    /* (clang: a lone member function, by its argument count) */
    if (!viable_count && !operator_form && object && candidates.size() == 1 &&
        closing && !name.is_operator()) {
        ParameterList parameters = candidates[0].function.parameters();
        uint32_t before = explicit_object(candidates[0].function);
        if (Checked counted = count_matches(
                context, *closing, arguments.size(), *written_arguments,
                parameters.required() - before, parameters.size() - before,
                parameters.variadic(), candidates[0].function);
            !counted)
            return counted.failure();
    }
    if (!viable_count && built_in_types)
        return Optional<Function>();
    if (!viable_count)
        return unexplained(this->none_viable(none_viable, attempt));
    /* [over.match.best]/3: one viable function alone has no rival, by
       whatever conversions or ellipsis (initializing its parameters
       converts the arguments, [expr.call]/7, or finds there is no
       implicit conversion sequence, [over.match.viable]/3, and says
       why) */
    /* (of member functions, clang ranks a lone viable one among others,
       and reports why none is viable) */
    /* (an operator's are always ranked: a member's implied object is one
       of the operands) */
    /* ([ext:gnu_attributes]: nor one that may be disabled) */
    if (viable_count == 1 && !attempt.ranked && !operator_form && !of_guides &&
        (!object || (candidates.size() == 1 && !any_refused)) &&
        !EnableIfRules::has_conditions(candidate_at(attempt, 0).function)) {
        Function only = candidate_at(attempt, 0).function;
        uint32_t before = explicit_object(only);
        if (object && !before &&
            ranking.implicit_object(*object, only,
                                    candidate_at(attempt, 0).introduction)
                    .form == ConversionSequence::Form::Bad)
            return object_not_bound(only);
        /* [over.ics.list]/6: an array from a list needs a conversion of each
           element, which initializing it (brace elision) would not ask for;
           a designated-initializer-list's conversion has fewer extensions
           than the initialization ([impl.clang]) */
        uint32_t position = 0;
        for (Parameter declared_as : only.parameters()) {
            if (before) {
                before = 0;
                continue;
            }
            Type declared = declared_as.type;
            if (position == arguments.size())
                break;
            Expression argument = arguments[position++];
            Type parameter = declared;
            if (auto reference = declared.as_reference())
                parameter = reference->referred();
            bool first = position == 1;
            if (argument.kind() != ExpressionKind::BracedList)
                continue;
            bool designated = false;
            for (Expression clause : argument.arguments())
                designated =
                    designated || clause.kind() == ExpressionKind::Designated;
            if (!designated && !parameter.as_array() &&
                !(first && takes(declared, listed)))
                continue;
            auto sequence = to_parameter(argument, declared, first);
            if (!sequence)
                return sequence.failure();
            if (sequence->form == ConversionSequence::Form::Bad)
                return context.ill_formed(at, "over.match.viable", none_viable,
                                          name);
        }
        /* (a deleted one no argument converts to is not viable: initializing
           the parameters would not say so) */
        if (only.is_deleted()) {
            if (Checked ranked = rank(attempt); !ranked)
                return ranked.failure();
            if (!has_sequences(attempt, 0))
                return unexplained(this->none_viable(none_viable, attempt));
        }
        tell_used(candidate_at(attempt, 0));
        if (only.is_deleted())
            return deleted_chosen(only, attempt);
        selected = candidate_at(attempt, 0);
        return Optional<Function>(only);
    }
    if (Checked ranked = rank(attempt); !ranked)
        return ranked.failure();
    /* [over.match.best]/3: "If there is exactly one viable function that
       is a better function than all other viable functions, then it is
       the one selected by overload resolution; otherwise the call is
       ill-formed" */
    ViableOrder order{.resolution = *this, .attempt = attempt};
    auto choice = best_choice(order, viable_count);
    if (!choice)
        return choice.failure();
    Optional<uint32_t> best = choice->best;
    if (!best && built_in_types)
        return Optional<Function>();
    if (!best)
        return this->none_viable(none_viable, attempt);
    bool unique = choice->unique;
    /* (the built-in one is chosen when it is better than the best, or than
       each of those none of which is) */
    bool built_in = built_in_types.has_value();
    for (uint32_t row = 0; built_in && row < viable_count; row++) {
        if (!order.candidate(row) || (unique && row != *best))
            continue;
        auto against = built_in_against(attempt, row);
        if (!against)
            return against.failure();
        built_in = *against == BuiltIn::Better;
        if (unique && *against == BuiltIn::Ambiguous)
            return context.ill_formed(
                at, "over.match.oper",
                "use of overloaded operator '{}' is ambiguous (with operand "
                "types '{}' and '{}')",
                preprocessing_op_or_punc_spelling(name.operator_token()),
                arguments[0].type(), arguments[1].type());
    }
    if (built_in)
        return Optional<Function>();
    if (unique && operator_form)
        warn_ambiguous_reversed(*best, attempt);
    if (unique)
        tell_used(candidate_at(attempt, *best));
    if (unique && candidate_at(attempt, *best).function.is_deleted())
        return deleted_chosen(candidate_at(attempt, *best).function, attempt);
    if (unique) {
        selected = candidate_at(attempt, *best);
        /* the chosen row alone is kept, for initialization */
        uint32_t width = this->width();
        for (uint32_t i = 0; i < width; i++)
            attempt.sequences.set(i, attempt.sequences[*best * width + i]);
        attempt.sequences.truncate(width);
        return Optional<Function>(selected->function);
    }
    /* (clang notes the candidates the best is not better than, itself
       among them) */
    for (uint32_t f = 0; f < viable_count; f++)
        if (has_sequences(attempt, f))
            tell_used(candidate_at(attempt, f));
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
            operator_symbol(name), arguments[0].type());
    else
        ambiguity = context.ill_formed(at, "over.match.best", ambiguous, name);
    Failed failed = *ambiguity;
    for (uint32_t f = 0; f < viable_count; f++)
        if (f == *best ||
            (has_sequences(attempt, f) && !better(attempt, *best, f)))
            candidate_note(candidate_at(attempt, f).function);
    return failed;
}

} // namespace cplusplus::sema2
