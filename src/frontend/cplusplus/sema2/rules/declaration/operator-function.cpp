/*
 * operator-function.cpp: [over.oper] the declaration of an operator
 * function: where it may be declared and how many operands it has.
 */
#include "declarations.h"

namespace cplusplus::sema2
{

/* what an operator function of the operator may be: [over.unary]/1 a
   prefix unary operator function, [over.binary]/1 a binary one, both for
   + - * & ([over.oper]/2) and the increment and decrement operators
   ([over.inc]/1); [over.ass]/1, [over.call]/1, [over.sub]/1,
   [over.ref]/1: these "shall be a non-static member function" */
struct OperatorForm {
    bool unary;
    bool binary;
    bool member_only;
    bool any_count;
};

static OperatorForm operator_form(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
    case PreprocessingOpOrPunc::Star:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::PlusPlus:
    case PreprocessingOpOrPunc::MinusMinus:
        return {.unary = true,
                .binary = true,
                .member_only = false,
                .any_count = false};
    case PreprocessingOpOrPunc::Tilde:
    case PreprocessingOpOrPunc::Exclamation:
    /* (co_await) */
    case PreprocessingOpOrPunc::Count:
        return {.unary = true,
                .binary = false,
                .member_only = false,
                .any_count = false};
    case PreprocessingOpOrPunc::Arrow:
        return {.unary = true,
                .binary = false,
                .member_only = true,
                .any_count = false};
    case PreprocessingOpOrPunc::Equal:
    case PreprocessingOpOrPunc::LeftBracket:
        return {.unary = false,
                .binary = true,
                .member_only = true,
                .any_count = false};
    case PreprocessingOpOrPunc::LeftParenthesis:
        return {.unary = false,
                .binary = false,
                .member_only = true,
                .any_count = true};
    default:
        return {.unary = false,
                .binary = true,
                .member_only = false,
                .any_count = false};
    }
}

/* a class or an enumeration, or a reference to one (a dependent type may
   become one: each specialization is checked) */
static bool class_or_enumeration(Type type)
{
    type = type.without_reference();
    return type.as_class() || type.as_enumeration() || type.is_dependent();
}

bool DeclarationRules::has_class_operand(ParameterList parameters)
{
    bool typed = false;
    for (Parameter parameter : parameters)
        typed = typed || class_or_enumeration(parameter.type);
    return typed;
}

/* [lex.ccon]: a character type */
static bool literal_character(FundamentalType t)
{
    return t == FundamentalType::Char || t == FundamentalType::WcharT ||
           t == FundamentalType::Char8T || t == FundamentalType::Char16T ||
           t == FundamentalType::Char32T;
}

/* [over.literal]/2: "A declaration whose declarator-id is a
   literal-operator-id shall be a declaration of a namespace-scope function
   or function template"; /3: its parameter-declaration-clause one of the
   listed ones, none with a default argument.  A template's (/5, /6) has
   none */
Checked DeclarationRules::literal_operator(Location id,
                                           ParameterList parameters,
                                           bool member)
{
    if (member)
        return context.ill_formed(id, "over.literal",
                                  "a literal operator shall be a "
                                  "namespace-scope function");
    bool fits = !parameters.variadic() && parameters.size() <= 2;
    uint32_t i = 0;
    Optional<Type> first;
    for (Parameter parameter : parameters) {
        if (parameter.has_default)
            return context.ill_formed(parameter.where, "over.literal",
                                      "a literal operator's parameter shall "
                                      "not have a default argument");
        Type type = context.unqualified(parameter.type);
        if (i++ == 0) {
            first = type;
            continue;
        }
        fits = fits && type == Type::fundamental(context.size_type());
    }
    if (fits && first) {
        if (auto pointer = first->as_pointer()) {
            Type to = pointer->pointee();
            fits = to.qualifiers() == CvQualifiers{.const_ = true} &&
                   literal_character(to.fundamental_type()) &&
                   (parameters.size() == 2 ||
                    to.fundamental_type() == FundamentalType::Char);
        } else {
            FundamentalType t = first->fundamental_type();
            fits = parameters.size() == 1 &&
                   (literal_character(t) ||
                    t == FundamentalType::UnsignedLongLongInt ||
                    t == FundamentalType::LongDouble);
        }
    }
    if (!fits)
        return context.ill_formed(id, "over.literal",
                                  "a literal operator's parameters are not "
                                  "one of the lists allowed");
    return done;
}

/* [over.oper]/1: `name`, an operator-function-id at `id` whose declarator
   declares no function ([over.literal], [class.conv.fct] too; clang's
   words) */
Failed DeclarationRules::names_no_function(SyntaxElement id, Name name,
                                           Optional<Type> converted_to)
{
    if (declarator_of == DeclaratorOf::Typedef)
        return context.ill_formed(id, "dcl.typedef",
                                  "typedef name must be an identifier");
    const char *what = "variable or data member";
    if (declarator_of == DeclaratorOf::Parameter)
        what = "parameter";
    if (converted_to)
        return context.ill_formed(id, "class.conv.fct",
                                  "'operator {}' cannot be the name of a {}",
                                  *converted_to, what);
    return context.ill_formed(id, "over.oper",
                              "'{}' cannot be the name of a {}", name, what);
}

/* [over.inc]/1: "If the function is a non-static member function with one
   parameter (which shall be of type int) or a non-member function with two
   parameters (the second shall be of type int)" */
Checked DeclarationRules::postfix_parameter(Name name, ParameterList parameters,
                                            bool member)
{
    bool increment = name.operator_token() == PreprocessingOpOrPunc::PlusPlus;
    if (!increment &&
        name.operator_token() != PreprocessingOpOrPunc::MinusMinus)
        return done;
    uint32_t before = 1;
    if (member &&
        !(!parameters.empty() && (*parameters.begin()).explicit_object))
        before = 0;
    if (parameters.size() != before + 1)
        return done;
    Optional<Parameter> last;
    for (Parameter parameter : parameters)
        last = parameter;
    if (last->type.is_dependent() ||
        last->type.unqualified() == Type::fundamental(FundamentalType::Int))
        return done;
    const char *which = "decrement";
    if (increment)
        which = "increment";
    return context.ill_formed(last->where, "over.inc",
                              "parameter of overloaded post-{} operator must "
                              "have type 'int' (not '{}')",
                              which, last->type);
}

/* [over.oper]/7: "An operator function shall either be a non-static
   member function or be a non-member function that has at least one
   parameter whose type is a class, a reference to a class, an
   enumeration, or a reference to an enumeration"; /10: "Operator
   functions cannot have more or fewer parameters than the number
   required for the corresponding operator"; the messages are clang's */
Checked DeclarationRules::operator_function(Location id, Name name,
                                            ParameterList parameters,
                                            bool member, bool static_)
{
    if (name.is_literal_operator())
        return literal_operator(id, parameters, member);
    OperatorForm form = operator_form(name.operator_token());
    /* [ext:clang_later_edition_features]: a static operator() or
       operator[] is C++23's */
    bool later =
        name.operator_token() == PreprocessingOpOrPunc::LeftParenthesis ||
        name.operator_token() == PreprocessingOpOrPunc::LeftBracket;
    if (member && static_ && later)
        context.extension_warning(
            id, "c++23-extensions",
            "declaring overloaded '{}' as 'static' is a C++23 "
            "extension",
            name);
    if (member && static_ && !later)
        return context.ill_formed(id, "over.oper",
                                  "overloaded '{}' cannot be a static member "
                                  "function",
                                  name);
    if (form.member_only && !member)
        return context.ill_formed(id, "over.oper",
                                  "overloaded '{}' must be a non-static "
                                  "member function",
                                  name);
    if (parameters.variadic() && !form.any_count)
        return context.ill_formed(id, "over.oper",
                                  "overloaded '{}' cannot be variadic", name);
    if (!member) {
        if (!has_class_operand(parameters))
            return context.ill_formed(id, "over.oper",
                                      "overloaded '{}' must have at least one "
                                      "parameter of class or enumeration "
                                      "type",
                                      name);
    }
    /* P2128R6 (C++23's [over.sub]/1): any number of parameters, default
       arguments too */
    bool subscript =
        name.operator_token() == PreprocessingOpOrPunc::LeftBracket &&
        context.has(LanguageFeature::MultidimensionalSubscript);
    /* /10: "An operator function cannot have default arguments
       ([dcl.fct.default]), except where explicitly stated below" */
    if (name.operator_token() != PreprocessingOpOrPunc::LeftParenthesis &&
        !subscript)
        for (Parameter parameter : parameters)
            if (parameter.has_default)
                return context.ill_formed(parameter.where, "over.oper",
                                          "parameter of overloaded '{}' "
                                          "cannot have a default argument",
                                          name);
    if (form.any_count || subscript)
        return done;
    /* (clang counts the object parameter) */
    uint32_t operands = parameters.size();
    bool explicit_object =
        !parameters.empty() && (*parameters.begin()).explicit_object;
    if (member && !explicit_object)
        operands++;
    if ((operands == 1 && form.unary) || (operands == 2 && form.binary))
        return postfix_parameter(name, parameters, member);
    const char *arity = "binary";
    if (form.unary && form.binary)
        arity = "unary or binary";
    else if (form.unary)
        arity = "unary";
    const char *noun = "parameters";
    if (operands == 1)
        noun = "parameter";
    ModelInteger count{.value = operands, .is_signed = false};
    return context.ill_formed(id, "over.oper",
                              "overloaded '{}' must be a {} operator (has {} "
                              "{})",
                              name, arity, count, noun);
}

} // namespace cplusplus::sema2
