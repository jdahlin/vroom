/*
 * initialization.cpp: [dcl.init] Initializers.
 */
#include "initialization.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../class/access.h"
#include "../conversion/standard-conversions.h"
#include "../expression/expressions.h"
#include "../overload/implicit-conversion-sequence.h"

#include <array>
#include <bit>
#include <math.h>
#include <stdio.h>
#include <ranges>

namespace cplusplus::sema2
{

/* [dcl.init]/16: "The form of initialization (using parentheses or =) is
   generally insignificant, but does matter when the initializer or the
   entity being initialized has a class type" */
Analysed<Expression>
InitializationRules::initialize(Type destination, const SyntaxElement &written)
{
    /* [temp.inst]/2: an object of the class is initialized */
    if (Checked made = TemplateRules(context).complete(destination); !made)
        return made.failure();
    using Result = Analysed<Expression>;
    return Initializer(written).visit(Overloaded{
        [&](Initializer) -> Result {
            return context.not_yet(written, "dcl.init", "this initializer");
        },
        [&](EqualInitializer equal) -> Result {
            SyntaxElement clause = syntax::equal_initializer_clause(equal);
            /* [dcl.init.list]/1: "List-initialization in a copy-initialization
               context is called copy-list-initialization" */
            if (!clause.is_token() && BracedInitList::accepts(clause.kind()))
                return list_initialize(destination, BracedInitList(clause),
                                       true);
            /* [dcl.init]/15: the = form is copy-initialization */
            ExpressionRules expressions(context);
            auto value = expressions.expression(clause);
            if (!value)
                return value.failure();
            return copy_initialize(destination, *value);
        },
        [&](ParenthesizedInitializer list) -> Result {
            return direct_initialize(destination, list);
        },
        [&](BracedInitList list) -> Result {
            return list_initialize(destination, list);
        },
    });
}

/* [dcl.init]/16: "The initialization that occurs ... for an initializer
   that is a parenthesized expression-list or a braced-init-list ... is
   called direct-initialization"; /14: "If the entity being initialized
   does not have class type, the expression-list in a parenthesized
   initializer shall be a single expression."  Of the model's scalar
   types the value is then /17.9's, as by copy-initialization (/17.8,
   std::nullptr_t to bool, which only direct-initialization allows, is
   not analysed yet) */
Analysed<Expression>
InitializationRules::direct_initialize(Type destination,
                                       ParenthesizedInitializer list)
{
    /* [temp.inst]/2: an object of the class is initialized */
    if (Checked made = TemplateRules(context).complete(destination); !made)
        return made.failure();
    if (destination.as_array())
        return context.not_yet(list, "dcl.init",
                               "a parenthesized initializer of an array");
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::parenthesized_initializer_items(list, &items);
    /* [temp.dep.expr]: T(args) of a dependent T, made at instantiation */
    if (destination.is_dependent()) {
        ScratchFrame<Expression> arguments(context.scratch);
        if (Checked analysed =
                ExpressionRules(context).call_arguments(items, &arguments);
            !analysed)
            return analysed.failure();
        return ExpressionRules(context).made_dependent(
            context.location(list), DependentForm::Construct, 0,
            arguments.span(), destination);
    }
    /* /17.6.2: constructors are considered */
    if (auto c = destination.as_class()) {
        ScratchFrame<Expression> arguments(context.scratch);
        if (Checked analysed =
                ExpressionRules(context).call_arguments(items, &arguments);
            !analysed)
            return analysed.failure();
        return construct(entity.written, *c, arguments);
    }
    if (items.size() != 1)
        return excess_elements();
    ExpressionRules expressions(context);
    auto value = expressions.expression(items[0]);
    if (!value)
        return value.failure();
    return copy_initialize(destination, *value);
}

/* [dcl.init.list]/3: "List-initialization of an object or reference of
   type T is defined as follows", of the model's types: no class, no
   aggregate (an array's is [dcl.init.aggr]) */
Analysed<Expression> InitializationRules::list_initialize(Type destination,
                                                          BracedInitList list,
                                                          bool copy)
{
    /* [temp.inst]/2: an object of the class is initialized */
    if (Checked made = TemplateRules(context).complete(destination); !made)
        return made.failure();
    if (auto c = destination.as_class()) {
        ScratchFrame<SyntaxElement> items(context.scratch);
        if (!syntax::braced_init_list_items(list, &items))
            return context.not_yet(list, "dcl.init.list",
                                   "a designated-initializer-list");
        return class_list_initialize(destination, *c, items, list, copy);
    }
    /* /3.4: "Otherwise, if T is an aggregate, aggregate initialization is
       performed ([dcl.init.aggr])" */
    if (destination.as_array())
        return context.not_yet(list, "dcl.init.aggr",
                               "aggregate initialization of an array");
    ScratchFrame<SyntaxElement> items(context.scratch);
    /* /3.1: "If the braced-init-list contains a
       designated-initializer-list, T shall be an aggregate class" */
    if (!syntax::braced_init_list_items(list, &items))
        return context.not_yet(list, "dcl.init.list",
                               "a designated-initializer-list");
    /* /3.11: "Otherwise, if the initializer list has no elements, the
       object is value-initialized." */
    if (items.empty()) {
        /* [dcl.init]/9: "A program that calls for default-initialization
           or value-initialization of an entity of reference type is
           ill-formed." */
        if (destination.as_reference())
            return context.not_yet(list, "dcl.init.list",
                                   "a reference initialized by {}");
        return value_initialize(destination, context.location(list));
    }
    /* /3.12: "Otherwise, the program is ill-formed." */
    if (items.size() != 1)
        return excess_elements();
    SyntaxElement element = items[0];
    if (element.is(PreprocessingOpOrPunc::Ellipsis) ||
        (!element.is_token() && BracedInitList::accepts(element.kind())))
        return context.not_yet(element, "dcl.init.list",
                               "a braced-init-list or pack expansion in "
                               "a braced-init-list");
    ExpressionRules expressions(context);
    auto value = expressions.expression(element);
    if (!value)
        return value.failure();
    /* /3.9: "Otherwise, if the initializer list has a single element of
       type E and either T is not a reference type or its referenced type
       is reference-related to E, the object or reference is initialized
       from that element (by copy-initialization for
       copy-list-initialization, or by direct-initialization for
       direct-list-initialization); if a narrowing conversion (see below)
       is required to convert the element to T, the program is
       ill-formed." */
    if (destination.as_reference())
        return copy_initialize(destination, *value);
    return list_element(destination, *value);
}

Analysed<Expression> InitializationRules::list_element(Type destination,
                                                       Expression value)
{
    Type source = value.type();
    if (source.is_arithmetic() || source.as_pointer() || source.as_array() ||
        source.as_function_type()) {
        auto converted = pointer_value(value);
        if (!converted)
            return converted.failure();
        auto checked = check_narrowing(destination, *converted);
        if (!checked)
            return checked.failure();
    }
    return copy_initialize(destination, value);
}

/* [dcl.init]/8: "To value-initialize an object of type T means: ...
   otherwise, the object is zero-initialized"; /6: "if T is a scalar type
   ([basic.types]), the object is initialized to the value obtained by
   converting the integer literal 0 (zero) to T" */
Analysed<Expression> InitializationRules::value_initialize(Type destination,
                                                           Location at)
{
    /* [temp.inst]/2: an object of the class is initialized */
    if (Checked made = TemplateRules(context).complete(destination); !made)
        return made.failure();
    Type type = destination.unqualified();
    if (type.as_pointer()) {
        Expression zero = new (context)
            LiteralExpression(at, Type::fundamental(FundamentalType::Int), 0,
                              LiteralCategory::Integer);
        return new (context)
            ConversionExpression(zero, type, ConversionKind::NullPointer);
    }
    if (type == Type::fundamental(FundamentalType::StdNullptrT))
        return new (context)
            LiteralExpression(at, type, 0, LiteralCategory::Pointer);
    if (type == Type::fundamental(FundamentalType::Bool))
        return new (context)
            LiteralExpression(at, type, 0, LiteralCategory::Boolean);
    if (type.is_floating_point())
        return new (context)
            LiteralExpression(at, type, 0, LiteralCategory::Floating);
    if (type.is_integral())
        return new (context)
            LiteralExpression(at, type, 0, LiteralCategory::Integer);
    return context.not_yet(at, "dcl.init", "value-initialization of this type");
}

/* clang: "excess elements in scalar initializer", at the declarator-id */
Failed InitializationRules::excess_elements()
{
    return context.ill_formed(entity_place(), "dcl.init",
                              "excess elements in scalar initializer");
}

namespace
{

/* a 64-bit constant of the model as the mathematical value of `type`'s:
   sign-extended for a signed type */
common::Int128 integer_value(const Context &context, uint64_t value,
                             FundamentalType type)
{
    if (context.is_signed(type))
        return static_cast<int64_t>(value);
    return value;
}

} // namespace

/*
 * [dcl.init.list]/7: "A narrowing conversion is an implicit conversion
 *   - from a floating-point type to an integer type, or
 *   - from long double to double or float, or from double to float,
 *     except where the source is a constant expression and the actual
 *     value after conversion is within the range of values that can be
 *     represented (even if it cannot be represented exactly), or
 *   - from an integer type or unscoped enumeration type to a
 *     floating-point type, except where the source is a constant
 *     expression and the actual value after conversion will fit into the
 *     target type and will produce the original value when converted back
 *     to the original type, or
 *   - from an integer type or unscoped enumeration type to an integer type
 *     that cannot represent all the values of the original type, except
 *     where the source is a constant expression whose value after integral
 *     promotions will fit into the target type, or
 *   - from a pointer type or a pointer-to-member type to bool."
 * Ported from sema/declaration/initializer.cpp's narrowing; the messages
 * are clang's (an error of -Wc++11-narrowing, after which it goes on).
 */
Checked InitializationRules::check_narrowing(Type destination,
                                             Expression source)
{
    Type from_type = source.type().unqualified();
    Type to_type = destination.unqualified();
    Location at = source.where();
    if (from_type.as_pointer()) {
        if (to_type == Type::fundamental(FundamentalType::Bool)) {
            (void)context.ill_formed(at, "dcl.init.list",
                                     "type '{}' cannot be narrowed to '{}' "
                                     "in initializer list",
                                     from_type, to_type);
            context.note(at, "insert an explicit cast to silence this {}",
                         "issue");
        }
        return done;
    }
    if (!from_type.is_arithmetic() || !to_type.is_arithmetic())
        return done;
    FundamentalType f = from_type.fundamental_type();
    FundamentalType t = to_type.fundamental_type();
    if (from_type.is_floating_point() && to_type.is_integral()) {
        narrowed = true;
        (void)context.ill_formed(at, "dcl.init.list",
                                 "type '{}' cannot be narrowed to '{}' in "
                                 "initializer list",
                                 from_type, to_type);
        context.note(at, "insert an explicit cast to silence this {}", "issue");
        return done;
    }
    bool may_narrow = false;
    if (from_type.is_floating_point()) {
        may_narrow =
            (f == FundamentalType::LongDouble &&
             t != FundamentalType::LongDouble) ||
            (f == FundamentalType::Double && t == FundamentalType::Float);
    } else if (to_type.is_floating_point()) {
        may_narrow = true;
    } else {
        unsigned wf = context.width(f);
        unsigned wt = context.width(t);
        bool sf = context.is_signed(f);
        bool st = context.is_signed(t);
        bool all = false;
        if (f == FundamentalType::Bool)
            all = true;
        else if (t == FundamentalType::Bool)
            all = false;
        else if (sf == st)
            all = wt >= wf;
        else if (!sf && st)
            all = wt > wf;
        may_narrow = !all;
    }
    if (!may_narrow)
        return done;
    /* (long double's values are not in the model, nor are those of an
       integer wider than 64 bits) */
    if (unmodelled_floating(f) || unmodelled_floating(t) ||
        context.width(f) > 64 || context.width(t) > 64)
        return context.not_yet(at, "dcl.init.list",
                               "a narrowing check of this type");
    refused_quietly = false;
    auto value = evaluate(source, Report::Nothing);
    if (!value)
        return value.failure();
    if (!*value) {
        /* (whether a call or an address is a constant expression is not
           analysed yet: no claim that it is none) */
        if (refused_quietly)
            return context.not_yet(at, "dcl.init.list",
                                   "a narrowing check of a value whose "
                                   "constancy is not analysed");
        (void)context.ill_formed(at, "dcl.init.list",
                                 "non-constant-expression cannot be narrowed "
                                 "from type '{}' to '{}' in initializer list",
                                 from_type, to_type);
        context.note(at, "insert an explicit cast to silence this {}", "issue");
        return done;
    }
    uint64_t v = **value;
    OperationValue converted = context.converted_value(v, f, t);
    bool narrows = false;
    if (from_type.is_floating_point()) {
        /* within the range: a finite value stays finite */
        auto before = std::bit_cast<double>(v);
        auto after = std::bit_cast<double>(converted.value);
        narrows = isfinite(before) && !isfinite(after);
    } else if (to_type.is_floating_point()) {
        OperationValue back = context.converted_value(converted.value, t, f);
        narrows = back.fault != OperationFault::None || back.value != v;
    } else {
        narrows = integer_value(context, v, f) !=
                  integer_value(context, converted.value, t);
    }
    if (!narrows)
        return done;
    narrowed = true;
    if (from_type.is_floating_point()) {
        std::array<char, 40> printed{};
        snprintf(printed.data(), printed.size(), "%e",
                 std::bit_cast<double>(v));
        (void)context.ill_formed(at, "dcl.init.list",
                                 "constant expression evaluates to {} which "
                                 "cannot be narrowed to type '{}'",
                                 static_cast<const char *>(printed.data()),
                                 to_type);
    } else {
        (void)context.ill_formed(
            at, "dcl.init.list",
            "constant expression evaluates to {} which cannot be narrowed "
            "to type '{}'",
            ModelInteger{.value = v, .is_signed = context.is_signed(f)},
            to_type);
    }
    context.note(at, "insert an explicit cast to silence this {}", "issue");
    return done;
}

/* [dcl.init]/17: "The semantics of initializers are as follows.  The
   destination type is the type of the object or reference being
   initialized and the source type is the type of the initializer
   expression." */
Analysed<Expression>
InitializationRules::copy_initialize(Type destination, Expression initializer)
{
    /* [temp.inst]/2: the classes the conversion inspects */
    if (Checked made = ConversionSequenceRules(context).complete_inspected(
            initializer.type(), destination);
        !made)
        return made.failure();

    /* [temp.dep.expr]: the destination or the source decided at
       instantiation */
    if (destination.is_dependent() || initializer.is_type_dependent()) {
        /* (the entity's kind kept: a return's diagnostics differ) */
        return ExpressionRules(context).made_dependent(
            initializer.where(), DependentForm::Initialize,
            static_cast<uint8_t>(entity.kind),
            CheckedSpan<const Expression>(&initializer, 1), destination);
    }
    /* 17.2: "If the destination type is a reference type, see
       [dcl.init.ref]" */
    if (auto reference = destination.as_reference())
        return bind_reference(*reference, initializer);
    /* 17.1-17.8: braced-init-lists, references, character arrays, (),
       arrays, class types and class source types: the model has only
       fundamental types, so none of them applies yet */

    /* 17.9: "Otherwise, the initial value of the object being initialized
       is the (possibly converted) value of the initializer expression.  A
       standard conversion sequence ([conv]) will be used, if necessary, to
       convert the initializer expression to the cv-unqualified version of
       the destination type" */
    /* 17.5: an array is initialized from a parenthesized expression-list
       or a braced-init-list: "Otherwise, ... the program is ill-formed"
       (clang: "array initializer must be an initializer list") */
    if (destination.as_array())
        return context.ill_formed(initializer.where(), "dcl.init",
                                  "an array initialized by an expression");
    /* [conv.array]/1: an array as a value is converted to a pointer to its
       first element */
    Type source = initializer.type();
    /* [conv.array], [conv.func]: an array or a function is no value of
       its own type: a pointer, or nothing ([dcl.init]/17.9) */
    if (source.as_array() || source.as_function_type()) {
        if (auto pointer = destination.as_pointer())
            return pointer_conversion(destination, *pointer, initializer);
        return converted_value(destination, initializer);
    }
    /* [over.ics.scs]: the identity conversion; [conv.lval]/1: "A glvalue
       ([basic.lval]) of a non-function, non-array type T can be converted
       to a prvalue"
       (the initializer's own cv-qualifiers go with it: the prvalue's type
       is "the cv-unqualified version of T") */
    /* [dcl.init]/17.6.2: a class from a derived class's object is
       initialized by the base's constructors, whose copy constructor's
       const B& binds the base class subobject ([dcl.init.ref]/5.1.1) */
    if (derived_to_base(source, destination)) {
        Class derived = *source.as_class();
        Class base = *destination.as_class();
        if (Checked checked =
                base_conversion(initializer.where(), derived, base);
            !checked)
            return checked.failure();
        if (initializer.is_prvalue())
            initializer = new (context) Materialize(initializer);
        return class_copy(new (context) BaseSubobject(initializer, base));
    }
    if (!(source.unqualified() == destination.unqualified())) {
        if (auto pointer = destination.as_pointer())
            return pointer_conversion(destination, *pointer, initializer);
        return converted_value(destination, initializer);
    }
    if (initializer.is_prvalue())
        return initializer;
    if (initializer.type().as_class())
        return class_copy(initializer);
    return new (context) LvalueToRvalue{initializer};
}

/* [class.copy.ctor]/14: "The implicitly-defined copy/move constructor for
   a non-union class X performs a memberwise copy/move of its bases and
   members"; /15: "The implicitly-defined copy/move constructor for a
   union X copies the object representation ([basic.types]) of X".  A
   class of the model declares no constructor, so its copy constructor is
   the implicit one, trivial ([class.copy.ctor]/11), its members' too: the
   copy is the object's bytes, modelled as the glvalue's value.  (Its
   parameter is a const X&, which a volatile glvalue does not bind to:
   clang's "no matching constructor", not analysed yet.)  A class that
   declares a copy or move constructor ([class.copy.ctor]/1) is copied by
   the one overload resolution chooses ([dcl.init]/17.6.2) */
Analysed<Expression> InitializationRules::class_copy(Expression glvalue)
{
    Class c = *glvalue.type().as_class();
    if (c.declares_copy_constructor()) {
        ScratchFrame<Expression> arguments(context.scratch);
        arguments.append(glvalue);
        auto made = construct(entity.written, c, arguments);
        /* [over.match.copy]/1.1: of the converting constructors alone */
        if (made && made->kind() == ExpressionKind::Construct &&
            made->called().is_explicit())
            return context.not_yet(glvalue.where(), "over.match.copy",
                                   "an explicit copy or move constructor");
        return made;
    }
    if (c.has_nontrivial_copy())
        return context.not_yet(glvalue.where(), "class.copy.ctor",
                               "an implicitly-defined non-trivial copy "
                               "constructor");
    if (glvalue.type().is_volatile())
        return context.not_yet(glvalue.where(), "class.copy.ctor",
                               "copying a volatile object of class type");
    return new (context) LvalueToRvalue{glvalue};
}

/* [dcl.init]/17.9: an object of a type other than a pointer's from an
   initializer of another type: the initializer's prvalue ([conv.lval],
   [conv.array], [conv.func]: the first group of [conv]/1) converted by
   the third group's conversion ([conv.prom], [conv.integral],
   [conv.bool]), then "the cv-unqualified version of the destination
   type" is the value's (the second group, [conv.qual], is a pointer's
   alone) */
Analysed<Expression>
InitializationRules::converted_value(Type destination, Expression initializer)
{
    if (destination.as_class() || initializer.type().as_class())
        return context.not_yet(initializer.where(), "dcl.init",
                               "a conversion to or from a class type");
    auto value = pointer_value(initializer);
    if (!value)
        return value.failure();
    auto converted = ConversionRules(context).arithmetic(*value, destination);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return no_conversion(destination, initializer);
    warn_changed_value(destination, initializer, **converted);
    return **converted;
}

/* [impl.clang] clang's messages: "cannot initialize a variable of type
   'D' with an lvalue of type 'S'" at the declarator-id, "cannot
   initialize return object of type ..." at the operand, and of a call's
   argument, whose function is then no viable function
   ([over.match.viable]/4), "no matching function for call to 'f'" at
   the callee.  S is the initializer's type as written, before the
   lvalue-to-rvalue conversion */
Failed InitializationRules::no_conversion(Type destination,
                                          Expression initializer)
{
    if (entity.kind == InitializedEntity::Kind::Argument && !entity.written)
        return context.ill_formed(*entity.place, "over.match.viable",
                                  "no matching function for call");
    if (entity.kind == InitializedEntity::Kind::Argument)
        return context.ill_formed(entity.written, "over.match.viable",
                                  "no matching function for call to '{}'",
                                  context.name(entity.written));
    if (entity.kind == InitializedEntity::Kind::ConstructorArgument)
        return context.ill_formed(entity_place(), "over.match.viable",
                                  "no matching constructor for "
                                  "initialization of '{}'",
                                  Declaration(*entity.constructed));
    if (entity.kind == InitializedEntity::Kind::Assignment)
        return incompatible_assignment(destination, initializer);
    Location at = initializer.where();
    const char *object = "return object";
    if (entity.kind != InitializedEntity::Kind::Return) {
        at = entity_place();
        object = "a variable";
    }
    const char *category = "rvalue";
    if (initializer.category() == ValueCategory::Lvalue)
        category = "lvalue";
    DiagnosticText message;
    context.format(message,
                   "cannot initialize {} of type '{}' with an {} of type '{}'",
                   object, destination, category, initializer.type());
    function_mismatch(message, destination, initializer.type());
    return context.ill_formed(at, "dcl.init", message.text());
}

/* [expr.ass]/3: the right operand that converts to no value of the left
   operand's type; clang's messages, which C's assignment rules shaped */
Failed InitializationRules::incompatible_assignment(Type destination,
                                                    Expression initializer)
{
    Type source = initializer.type().unqualified();
    Optional<PointerType> to = destination.as_pointer();
    Optional<PointerType> from = source.as_pointer();
    const char *pattern = "assigning to '{}' from incompatible type '{}'";
    if (to && from && !from->pointee().is_void()) {
        pattern = "incompatible pointer types assigning to '{}' from '{}'";
        if (to->pointee().unqualified() == from->pointee().unqualified())
            pattern = "assigning to '{}' from '{}' discards qualifiers";
    } else if (to && source.is_integral()) {
        pattern = "incompatible integer to pointer conversion assigning to "
                  "'{}' from '{}'";
    } else if (from && destination.is_integral()) {
        pattern = "incompatible pointer to integer conversion assigning to "
                  "'{}' from '{}'";
        if (from->pointee().unqualified() == destination.unqualified())
            pattern = "incompatible pointer to integer conversion assigning "
                      "to '{}' from '{}'; dereference with *";
    }
    return context.ill_formed(initializer.where(), "expr.ass", pattern,
                              destination, source);
}

/* the function type a type is or points to */
/* [impl.clang] the significant digits clang prints of a float's or a
   double's value, p the bits of its significand: in a note, APFloat's
   default (2 + p * 59 / 196), and in a -Wliteral-conversion warning
   ((p * 59 + 195) / 196) */
static unsigned significand_bits(FundamentalType type)
{
    if (type == FundamentalType::Float)
        return 24;
    return 53;
}
static unsigned note_digits(FundamentalType type)
{
    return 2 + significand_bits(type) * 59 / 196;
}
static unsigned warning_digits(FundamentalType type)
{
    return (significand_bits(type) * 59 + 195) / 196;
}

static Optional<FunctionType> function_of(Type type)
{
    if (auto pointer = type.as_pointer())
        type = pointer->pointee();
    return type.as_function_type();
}

/* an ordinal's suffix: "1st", "2nd", "3rd", "4th", ..., "11th", "12th",
   "13th", "21st" */
static const char *ordinal_suffix(uint32_t n)
{
    uint32_t last = n % 10;
    bool teen = n % 100 >= 11 && n % 100 <= 13;
    if (last == 1 && !teen)
        return "st";
    if (last == 2 && !teen)
        return "nd";
    if (last == 3 && !teen)
        return "rd";
    return "th";
}

/* [impl.clang] of two function types, where they first differ: the
   number of parameters, a parameter's type, then the return type */
void InitializationRules::function_mismatch(DiagnosticText &message,
                                            Type destination, Type source)
{
    auto to = function_of(destination);
    auto from = function_of(source);
    if (!to || !from)
        return;
    auto to_count = std::ranges::distance(to->parameter_types());
    auto from_count = std::ranges::distance(from->parameter_types());
    if (to_count != from_count) {
        context.format(message, ": different number of parameters ({} vs {})",
                       common::Int128{to_count}, common::Int128{from_count});
        return;
    }
    for (auto [at, parameter, against] :
         std::views::zip(std::views::iota(1u), to->parameter_types(),
                         from->parameter_types())) {
        if (parameter == against)
            continue;
        context.format(
            message, ": type mismatch at {}{} parameter ('{}' vs '{}')",
            common::Int128{at}, ordinal_suffix(at), parameter, against);
        return;
    }
    if (!(to->return_type() == from->return_type())) {
        context.format(message, ": different return type ('{}' vs '{}')",
                       to->return_type(), from->return_type());
        return;
    }
    if (to->is_noexcept() != from->is_noexcept())
        message.append(": different exception specifications");
}

/* [impl.clang] -Wconstant-conversion: clang warns when an integral
   conversion ([conv.integral]) to a narrower type changes a constant's
   value (not a conversion to bool, [conv.bool]; a change of sign at the
   same width is -Wsign-conversion's, which is off by default) */
void InitializationRules::warn_changed_value(Type destination,
                                             Expression initializer,
                                             Expression converted)
{
    if (converted.kind() != ExpressionKind::Conversion)
        return;
    if (converted.operand().type().is_floating_point() &&
        (converted.conversion() == ConversionKind::FloatingIntegral ||
         converted.conversion() == ConversionKind::Boolean)) {
        /* (not after a narrowing error, as clang) */
        if (!narrowed && !entity.from_list)
            warn_literal_conversion(destination, converted);
        return;
    }
    /* [impl.clang] -Wimplicit-const-int-float-conversion: an integer
       constant the conversion to a floating-point type rounds
       ([conv.fpint]/2); not after a narrowing error, which said it
       (clang says -Wconstant-conversion's after one, not this one) */
    if (converted.conversion() == ConversionKind::FloatingIntegral) {
        if (narrowed)
            return;
        auto known = evaluate(converted.operand(), Report::Nothing);
        if (!known || !*known)
            return;
        FundamentalType from = converted.operand().type().representation();
        bool from_signed = context.is_signed(from);
        common::Int128 before = **known;
        if (from_signed)
            before = static_cast<int64_t>(**known);
        OperationValue value = context.converted_value(
            **known, from, converted.type().representation());
        auto after =
            static_cast<common::Int128>(std::bit_cast<double>(value.value));
        if (before == after)
            return;
        context.warning(
            converted.operand().where(), "implicit-const-int-float-conversion",
            "implicit conversion from '{}' to '{}' changes value "
            "from {} to {}",
            initializer.type(), destination.unqualified(), before, after);
        return;
    }
    if (converted.conversion() != ConversionKind::Integral)
        return;
    auto known = evaluate(converted.operand(), Report::Nothing);
    if (!known || !*known)
        return;
    FundamentalType from = converted.operand().type().representation();
    FundamentalType to = converted.type().representation();
    if (context.width(to) >= context.width(from))
        return;
    uint64_t before = **known;
    uint64_t after = context.integral_value(before, to);
    bool from_signed = context.is_signed(from);
    bool to_signed = context.is_signed(to);
    /* (the 64 bits hold each value sign- or zero-extended, and the
       narrower type's are within the wider's: the same bits are the same
       value) */
    if (before == after)
        return;
    context.warning(initializer.where(), "constant-conversion",
                    "implicit conversion from '{}' to '{}' changes value "
                    "from {} to {}",
                    initializer.type(), destination,
                    ModelInteger{.value = before, .is_signed = from_signed},
                    ModelInteger{.value = after, .is_signed = to_signed});
}

/* [impl.clang] clang's -Wliteral-conversion: of a floating-point literal
   (in parentheses, after a unary + or -) converted to an integer type or
   bool, "implicit conversion from 'S' to 'D' changes value from X to Y"
   when the value changes, and "implicit conversion of out of range value
   from 'S' to 'D' is undefined" ([conv.fpint]/1) */
void InitializationRules::warn_literal_conversion(Type destination,
                                                  Expression converted)
{
    Expression source = converted.operand();
    Expression literal = source;
    if (literal.kind() == ExpressionKind::Unary &&
        (literal.unary_operator() == UnaryOperator::Minus ||
         literal.unary_operator() == UnaryOperator::Plus))
        literal = literal.operand();
    if (literal.kind() != ExpressionKind::Literal)
        return;
    auto known = evaluate(source, Report::Nothing);
    if (!known || !*known)
        return;
    FundamentalType from = source.type().representation();
    FundamentalType to = converted.type().representation();
    OperationValue value = context.converted_value(**known, from, to);
    if (value.fault == OperationFault::OutOfRange) {
        context.warning(source.where(), "literal-conversion",
                        "implicit conversion of out of range value from '{}' "
                        "to '{}' is undefined",
                        source.type(), destination);
        return;
    }
    auto before = std::bit_cast<double>(**known);
    auto after = static_cast<double>(static_cast<int64_t>(value.value));
    if (!context.is_signed(to))
        after = static_cast<double>(value.value);
    if (before == after)
        return;
    const char *pattern =
        "implicit conversion from '{}' to '{}' changes value from {} to {}";
    FloatingValue shown{.value = before, .digits = warning_digits(from)};
    if (to == FundamentalType::Bool) {
        const char *truth = "true";
        if (value.value == 0)
            truth = "false";
        context.warning(source.where(), "literal-conversion", pattern,
                        source.type(), destination.unqualified(), shown, truth);
        return;
    }
    context.warning(
        source.where(), "literal-conversion", pattern, source.type(),
        destination.unqualified(), shown,
        ModelInteger{.value = value.value, .is_signed = context.is_signed(to)});
}

/* the refusal of what constant evaluation does not analyse yet, unless
   the evaluation is silent: then no value */
Analysed<Optional<uint64_t>> InitializationRules::refuse(Report report,
                                                         Location at,
                                                         const char *subclause,
                                                         const char *what)
{
    if (report != Report::Refusals) {
        refused_quietly = true;
        return Optional<uint64_t>();
    }
    return context.not_yet(at, subclause, what);
}

/* [conv.lval]/1: the prvalue of `e` (a class type's is a copy,
   [class.copy.ctor], refused) */
Analysed<Expression> InitializationRules::prvalue(Expression e)
{
    if (e.is_prvalue())
        return e;
    if (e.type().as_class())
        return class_copy(e);
    return new (context) LvalueToRvalue{e};
}

/* [conv.array]/1: "An lvalue or rvalue of type 'array of N T' or 'array
   of unknown bound of T' can be converted to a prvalue of type 'pointer
   to T'"; [conv.func]/1: "An lvalue of function type T can be converted
   to a prvalue of type 'pointer to T'"; another operand's prvalue */
Analysed<Expression> InitializationRules::pointer_value(Expression e)
{
    if (auto array = e.type().as_array())
        return new (context)
            ConversionExpression(e, context.pointer_to(array->element()),
                                 ConversionKind::ArrayToPointer);
    if (e.type().as_function_type())
        return new (context) ConversionExpression(
            e, context.pointer_to(e.type()), ConversionKind::FunctionToPointer);
    return prvalue(e);
}

/* [conv.ptr]/3: "If B is an inaccessible ([class.access]) or ambiguous
   ([class.member.lookup]) base class of D, a program that necessitates
   this conversion is ill-formed."; [dcl.init.ref]/4 the same of a
   reference's binding: of the conversion a program necessitates, not of
   one overload resolution only ranks */
Checked InitializationRules::base_conversion(Location at, Class derived,
                                             Class base)
{
    if (derived.find_base(base).count > 1)
        return context.not_yet(at, "conv.ptr",
                               "a conversion to an ambiguous base class");
    return AccessRules(context).base_accessible(at, derived, base);
}

/* the same of a pointer `value` converted to `destination` */
Checked InitializationRules::pointer_base_conversion(Expression value,
                                                     Type destination)
{
    auto from = value.type().as_pointer();
    auto to = destination.as_pointer();
    if (!from || !to)
        return done;
    auto derived = from->pointee().as_class();
    auto base = to->pointee().as_class();
    if (!derived || !base || Declaration(*derived) == Declaration(*base))
        return done;
    return base_conversion(value.where(), *derived, *base);
}

/* [dcl.init]/17.9: a pointer initialized by a standard conversion
   sequence ([conv]: of pointers, [conv.ptr] and [conv.qual]) */
Analysed<Expression>
InitializationRules::pointer_conversion(Type declared, PointerType pointer,
                                        Expression initializer)
{
    Type destination = pointer.type().unqualified();
    Expression written = initializer;
    Type source = initializer.type();
    /* [conv.ptr]/1: "A null pointer constant can be converted to a pointer
       type; the result is the null pointer value of that type" */
    if (initializer.is_null_pointer_constant())
        return new (context) ConversionExpression(initializer, destination,
                                                  ConversionKind::NullPointer);
    /* [conv.array]/1, [conv.func]/1: an array or a function as a value is
       a pointer to it, which the conversions below may convert further */
    if (source.as_array() || source.as_function_type()) {
        auto converted = pointer_value(initializer);
        if (!converted)
            return converted.failure();
        initializer = *converted;
        source = initializer.type();
    }
    auto from = source.as_pointer();
    if (!from) {
        /* (a class's conversion function, [class.conv.fct]) */
        if (source.as_class())
            return context.not_yet(initializer.where(), "conv",
                                   "this conversion to a pointer");
        /* [conv]/1: no standard conversion makes a pointer of an integer
           other than a null pointer constant, of a floating-point type, of
           bool or of std::nullptr_t's other prvalues */
        return no_conversion(declared, written);
    }
    auto value = prvalue(initializer);
    if (!value)
        return value.failure();
    if (writable_string(written, destination))
        return context.not_yet(written.where(), "conv.qual",
                               "a string-literal converted to a pointer to "
                               "a non-const character");
    auto classified =
        ConversionRules(context).classify_pointer(*value, source, destination);
    if (!classified)
        return classified.failure();
    if (!*classified)
        return no_conversion(declared, written);
    if ((*classified)->operation == ConversionKind::Identity)
        return *value;
    if (Checked checked = pointer_base_conversion(*value, destination);
        !checked)
        return checked.failure();
    return new (context)
        ConversionExpression(*value, destination, (*classified)->operation);
}

/* [dcl.init.ref]/5: "A reference to type 'cv1 T1' is initialized by an
   expression of type 'cv2 T2' as follows" (no class types, whose
   derived-to-base and conversion functions it also covers, and no
   function types yet) */
Analysed<Expression>
InitializationRules::bind_reference(ReferenceType reference,
                                    Expression initializer)
{
    /* [temp.inst]/2: the classes the binding inspects (a derived class
       bound to a reference to its base) */
    if (Checked made = ConversionSequenceRules(context).complete_inspected(
            initializer.type(), reference.referred());
        !made)
        return made.failure();
    Type t1 = reference.referred();
    Type t2 = initializer.type();
    /* (5.1 of an array: of the same type only so far) */
    if (t1.as_array() && t1 == t2 && reference.is_lvalue() &&
        initializer.is_lvalue())
        return initializer;
    if (t1.as_array() || t2.as_array())
        return context.not_yet(initializer.where(), "dcl.init.ref",
                               "binding a reference to an array");
    CvQualifiers cv1 = t1.qualifiers();
    CvQualifiers cv2 = t2.qualifiers();
    /* [dcl.init.ref]/4: "'cv1 T1' is reference-related to 'cv2 T2' if T1
       is similar to T2, or T1 is a base class of T2"; "reference-compatible
       ... if a prvalue of type 'pointer to cv2 T2' can be converted to the
       type 'pointer to cv1 T1' via a standard conversion sequence"
       (similar types of the model: the same type but for cv) */
    bool related = t1.unqualified() == t2.unqualified();
    bool to_base = !related && derived_to_base(t2, t1);
    related = related || to_base;
    bool compatible = related && (!cv2.const_ || cv1.const_) &&
                      (!cv2.volatile_ || cv1.volatile_);
    if (t1.as_class() && !related)
        return context.not_yet(initializer.where(), "dcl.init.ref",
                               "binding a reference to another class type");
    if (to_base && compatible)
        return bind_to_base(reference, initializer);
    /* [class.bit]/3: "A non-const reference shall not bind to a
       bit-field"; a const one is bound to a temporary (5.4.2, not lowered
       yet) */
    if (!initializer.is_prvalue())
        if (auto field = designated_bit_field(initializer)) {
            if (reference.is_lvalue() && (!cv1.const_ || cv1.volatile_))
                return context.ill_formed(initializer.where(), "class.bit",
                                          "non-const reference cannot bind "
                                          "to bit-field '{}'",
                                          field->name());
            return context.not_yet(initializer.where(), "dcl.init.ref",
                                   "binding a reference to a bit-field");
        }
    /* 5.1: an lvalue reference and an lvalue initializer, T1
       reference-compatible with T2: "the reference is bound to the
       initializer expression lvalue" */
    if (reference.is_lvalue() && !initializer.is_prvalue() &&
        initializer.category() == ValueCategory::Lvalue && compatible)
        return initializer;
    /* 5.3.1: "If the initializer expression ... is an rvalue ... or
       function lvalue and 'cv1 T1' is reference-compatible with 'cv2
       T2'", the reference is bound to it: an rvalue reference to a
       function too */
    if (!reference.is_lvalue() && t2.as_function_type() && compatible)
        return initializer;
    /* 5.2: "Otherwise, if the reference is an lvalue reference to a type
       that is not const-qualified or is volatile-qualified, the program is
       ill-formed" */
    if (reference.is_lvalue() && (!cv1.const_ || cv1.volatile_))
        return context.ill_formed(initializer.where(), "dcl.init.ref",
                                  "an lvalue reference to a type not const, "
                                  "or volatile, bound to a temporary or to "
                                  "a less qualified type");
    /* 5.3.1: an initializer that "is an rvalue (but not a bit-field) or
       function lvalue and "cv1 T1" is reference-compatible with "cv2 T2""
       (of class type here: a scalar's temporary is not lowered yet); "If
       the converted initializer is a prvalue, its type T4 is adjusted to
       type "cv1 T4" ([conv.qual]) and the temporary materialization
       conversion ([conv.rval]) is applied.  In any case, the reference is
       bound to the resulting glvalue" */
    if (t1.as_class() && compatible &&
        initializer.category() != ValueCategory::Lvalue) {
        if (initializer.is_prvalue())
            return new (context) Materialize{initializer};
        return initializer;
    }
    /* 5.4.4: "if T1 is reference-related to T2 ... if the reference is
       an rvalue reference, the initializer expression shall not be an
       lvalue" */
    if (!reference.is_lvalue() && related &&
        initializer.category() == ValueCategory::Lvalue)
        return context.ill_formed(initializer.where(), "dcl.init.ref",
                                  "an rvalue reference bound to an lvalue");
    /* 5.3, 5.4: a temporary materialized ([conv.rval]) or one copied */
    return context.not_yet(initializer.where(), "dcl.init.ref",
                           "binding a reference to a temporary");
}

/* [dcl.init.ref]/5.1.1, /5.3.1: a reference to a base class bound to the
   base class subobject of the glvalue (a prvalue materialized first,
   [conv.rval]); "If T1 is reference-related to T2 ... and is an
   inaccessible ([class.access]) or ambiguous ([class.member.lookup]) base
   class of T2, a program that necessitates such a binding is ill-formed"
   (/4.note) */
Analysed<Expression> InitializationRules::bind_to_base(ReferenceType reference,
                                                       Expression initializer)
{
    Class derived = *initializer.type().as_class();
    Class base = *reference.referred().as_class();
    if (Checked checked = base_conversion(initializer.where(), derived, base);
        !checked)
        return checked.failure();
    bool lvalue = initializer.category() == ValueCategory::Lvalue;
    if (reference.is_lvalue() && !lvalue &&
        (!reference.referred().qualifiers().const_ ||
         reference.referred().qualifiers().volatile_))
        return context.ill_formed(initializer.where(), "dcl.init.ref",
                                  "an lvalue reference to a type not const, "
                                  "or volatile, bound to a temporary or to "
                                  "a less qualified type");
    if (!reference.is_lvalue() && lvalue)
        return context.ill_formed(initializer.where(), "dcl.init.ref",
                                  "an rvalue reference bound to an lvalue");
    if (initializer.is_prvalue())
        initializer = new (context) Materialize(initializer);
    return new (context) BaseSubobject(initializer, base);
}

/* [dcl.init.ref]/5 by a reference sequence: bound directly, a class
   prvalue after the temporary materialization conversion (5.3.1), or to
   a temporary of the converted value (5.4.2, not lowered yet); [dcl.init]
   /17.9 by a standard conversion sequence: the lvalue transformations,
   then the conversion classified */
Analysed<Expression>
InitializationRules::convert_argument(Type parameter, Expression argument,
                                      const ConversionSequence &sequence)
{
    if (sequence.reference &&
        sequence.conversion.operation == ConversionKind::DerivedToBase)
        return bind_to_base(*parameter.as_reference(), argument);
    /* [over.best.ics]/6: a class parameter of a derived class's argument
       is copy-initialized from it ([dcl.init]/17.6.2: by the
       base's constructors) */
    if (sequence.conversion.operation == ConversionKind::DerivedToBase &&
        parameter.as_class())
        return copy_initialize(parameter, argument);
    if (sequence.reference) {
        /* (a scalar's temporary is not lowered yet, as bind_reference) */
        if (sequence.temporary ||
            (argument.is_prvalue() && !argument.type().as_class()))
            return context.not_yet(argument.where(), "dcl.init.ref",
                                   "binding a reference to a temporary");
        if (argument.is_prvalue())
            return new (context) Materialize{argument};
        return argument;
    }
    auto value = pointer_value(argument);
    if (!value)
        return value.failure();
    if (sequence.conversion.operation == ConversionKind::DerivedToBase)
        if (Checked checked = pointer_base_conversion(*value, parameter);
            !checked)
            return checked.failure();
    Expression converted =
        ConversionRules(context).apply(*value, parameter, sequence.conversion);
    if (parameter.is_arithmetic())
        warn_changed_value(parameter, argument, converted);
    return converted;
}

/* [expr.const]/11: "A constant expression is either a glvalue core
   constant expression that refers to an entity that is a permitted result
   of a constant expression ..., or a prvalue core constant expression";
   /5.8: an lvalue-to-rvalue conversion is one only of an object "usable in
   constant expressions" (/4: a potentially-constant variable,
   constexpr or const integral, initialized by a constant expression).
   Of the model's prvalues: a literal, and the value of such a
   variable */
Analysed<bool> InitializationRules::is_constant(Expression prvalue)
{
    auto value = evaluate(prvalue, Report::Refusals);
    if (!value)
        return value.failure();
    return value->has_value();
}

Analysed<Optional<uint64_t>>
InitializationRules::constant_value(Expression prvalue)
{
    return evaluate(prvalue, Report::Refusals);
}

/* [expr.const]/10: "A converted constant expression of type T is an
   expression, implicitly converted to type T, where the converted
   expression is a constant expression and the implicit conversion sequence
   contains only ... integral conversions ([conv.integral]) other than
   narrowing conversions ([dcl.init.list])" (no floating-integral
   conversion among them) */
Analysed<Optional<uint64_t>>
InitializationRules::converted_constant(Type destination, Expression value,
                                        const char *what)
{
    Type from = value.type().unqualified();
    Type to = destination.unqualified();
    if (from.is_floating_point() && to.is_integral())
        return context.ill_formed(value.where(), "expr.const",
                                  "conversion from '{}' to '{}' is not "
                                  "allowed in a converted constant expression",
                                  from, to);
    /* (narrowing judged on the value before it is converted, so the
       conversion's own change-of-value warning is not given too) */
    if (from.is_integral() && to.is_integral() &&
        context.width(from.fundamental_type()) <= 64 &&
        context.width(to.fundamental_type()) <= 64) {
        FundamentalType f = from.fundamental_type();
        FundamentalType t = to.fundamental_type();
        auto own = copy_initialize(from, value);
        if (!own)
            return own.failure();
        auto before = constant_value(*own);
        if (!before)
            return before.failure();
        if (!*before)
            return Optional<uint64_t>();
        OperationValue after = context.converted_value(**before, f, t);
        /* (clang: "non-type template argument evaluates to 256, which
           cannot be narrowed to type 'unsigned char'") */
        if (integer_value(context, **before, f) !=
            integer_value(context, after.value, t))
            return context.ill_formed(
                value.where(), "expr.const",
                "{} evaluates to {}, which cannot be narrowed to type '{}'",
                what,
                ModelInteger{.value = **before,
                             .is_signed = context.is_signed(f)},
                to);
    }
    auto converted = copy_initialize(destination, value);
    if (!converted)
        return converted.failure();
    return constant_value(*converted);
}

/* [expr.const]/5.7: "an operation that would have undefined behavior":
   [expr.static.cast]/10, of an enumeration whose underlying type is not
   fixed, "the value is unchanged if the original value is within the
   range of the enumeration values ([dcl.enum]), and otherwise, the
   behavior is undefined" (/8: the values of a hypothetical integer type
   of M bits); false, and clang's note, of one outside them */
bool InitializationRules::within_enumeration(Expression conversion,
                                             uint64_t operand, Report report)
{
    auto e = conversion.type().as_enumeration();
    if (!e || e->has_fixed_underlying_type())
        return true;
    Type from = conversion.operand().type();
    bool from_signed =
        !from.is_floating_point() && context.is_signed(from.representation());
    if (from.is_floating_point())
        return true;
    unsigned m = e->value_bits();
    /* (M of 65 bits is refused before: the shifts below need M <= 64) */
    VCHECK(m <= 64);
    bool negative = from_signed && static_cast<int64_t>(operand) < 0;
    uint64_t low = 0, high = UINT64_MAX;
    if (e->has_signed_values()) {
        high = (uint64_t{1} << (m - 1)) - 1;
        low = ~high;
    } else if (m < 64) {
        high = (uint64_t{1} << m) - 1;
    }
    bool within = false;
    if (negative)
        within = e->has_signed_values() &&
                 static_cast<int64_t>(operand) >= static_cast<int64_t>(low);
    else
        within = operand <= high;
    if (within)
        return true;
    if (report == Report::Notes)
        context.note(
            conversion.where(),
            "integer value {} is outside the valid range of values "
            "[{}, {}] for the enumeration type '{}'",
            ModelInteger{.value = operand, .is_signed = from_signed},
            ModelInteger{.value = low, .is_signed = e->has_signed_values()},
            ModelInteger{.value = high, .is_signed = e->has_signed_values()},
            conversion.type());
    return false;
}

Analysed<Optional<uint64_t>> InitializationRules::evaluate(Expression prvalue,
                                                           Report report)
{
    switch (prvalue.kind()) {
    /* [temp.dep.constexpr]: its value is the instantiation's */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        return refuse(report, prvalue.where(), "temp.dep.constexpr",
                      "a value-dependent constant expression");
    /* [temp.dep.constexpr]: of a dependent type, the instantiation's */
    case ExpressionKind::TypeTrait:
        if (prvalue.is_value_dependent())
            return refuse(report, prvalue.where(), "temp.dep.constexpr",
                          "a value-dependent constant expression");
        return Optional<uint64_t>(prvalue.value());
    case ExpressionKind::Literal:
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
        return Optional<uint64_t>(prvalue.value());
    case ExpressionKind::LvalueToRvalue: {
        /* a call's glvalue (of a function returning a reference): the
           call's own rule, /5.2 */
        if (prvalue.operand().is_call() ||
            prvalue.operand().kind() == ExpressionKind::Assignment)
            return evaluate(prvalue.operand(), report);
        /* /5.8: through a pointer, the object it points to (addresses are
           not modelled yet) */
        if (prvalue.operand().kind() == ExpressionKind::Indirection)
            return refuse(report, prvalue.where(), "expr.const",
                          "a read through a pointer");
        /* a member of a constant object waits for the objects' values
           (aggregate initialization) */
        if (prvalue.operand().kind() == ExpressionKind::Member)
            return refuse(report, prvalue.where(), "expr.const",
                          "a read of a class member");
        auto variable = prvalue.operand().named().as_variable();
        if (!variable)
            return Optional<uint64_t>();
        if (!variable->is_potentially_constant()) {
            if (report == Report::Notes)
                note_not_constant(prvalue.operand(), *variable);
            return Optional<uint64_t>();
        }
        /* (none in its own initializer, `constexpr int b = b;`, nor before
           its definition: /5.8 asks an object "initialized with a constant
           expression", /4 its initializing declaration reachable; a const
           one initialized by a call is not constant-initialized, /2) */
        auto initializer = variable->initializer();
        if (!initializer) {
            /* [basic.life]/1: a defined variable whose initializer is not
               yet known is read inside it, before its lifetime begins;
               [expr.const]/5.8 asks one "whose lifetime began within the
               evaluation" or that is usable in constant expressions */
            if (report == Report::Notes && variable->is_defined()) {
                context.note(prvalue.operand().where(),
                             "read of object outside its lifetime is not "
                             "allowed in a {}",
                             "constant expression");
                context.note(variable->where(), "declared here");
            } else if (report == Report::Notes)
                note_read(prvalue.operand(), *variable,
                          "initializer of '{}' is unknown");
            return Optional<uint64_t>();
        }
        /* (a note is of this expression's operations, not of the
           variable's initializer) */
        if (variable->constant_state() == ConstantState::Unknown) {
            Report inner = report;
            if (report == Report::Notes)
                inner = Report::Nothing;
            bool outer_refused = refused_quietly;
            refused_quietly = false;
            context.begin_constant(*variable);
            auto value = evaluate(*initializer, inner);
            bool refused = refused_quietly;
            refused_quietly = outer_refused || refused;
            /* (a value is final; "not constant" only where no refusal
               was left unreported) */
            Optional<Optional<uint64_t>> found;
            if (value && (value->has_value() || !refused))
                found = *value;
            context.end_constant(*variable, found);
            if (!value)
                return value;
            if (*value || report != Report::Notes)
                return value;
        }
        if (variable->constant_state() == ConstantState::Constant)
            return Optional<uint64_t>(variable->constant_value());
        if (report == Report::Notes)
            note_read(prvalue.operand(), *variable,
                      "initializer of '{}' is not a constant expression");
        return Optional<uint64_t>();
    }
    /* /5.2: "an invocation of a non-constexpr function" is not a core
       constant expression; of a constexpr function, its evaluation
       decides */
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
        /* [expr.const]/5.2: "an invocation of a non-constexpr function" */
        if (prvalue.called().constexpr_kind() == ConstexprKind::None) {
            if (report == Report::Notes) {
                context.note(prvalue.where(),
                             "non-constexpr function '{}' cannot be used in "
                             "a constant expression",
                             prvalue.called().name());
                context.note(prvalue.called().where(), "declared here");
            }
            return Optional<uint64_t>();
        }
        return refuse(report, prvalue.where(), "expr.const",
                      "the constant evaluation of a call");
    /* (addresses are not modelled yet: no pointer's value is known) */
    case ExpressionKind::IndirectCall:
        return refuse(report, prvalue.where(), "expr.const",
                      "the constant evaluation of a call through a pointer");
    /* /5.1: "this ([expr.prim.this]), except in a constexpr function
       ([dcl.constexpr]) that is being evaluated as part of E" (no constexpr
       function's body is evaluated yet); a temporary of class type has no
       value of the model's */
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::Materialize:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
        return Optional<uint64_t>();
    /* /5.16: "a modification of an object ([expr.ass], [expr.post.incr],
       [expr.pre.incr]) unless it is applied to a non-volatile lvalue of
       literal type that refers to a non-volatile object whose lifetime
       began within the evaluation of E" (no object's lifetime begins in
       the expressions evaluated here: a constexpr function's body is not
       yet) */
    case ExpressionKind::Assignment:
    case ExpressionKind::PostIncrement:
        if (report == Report::Notes)
            context.note(prvalue.where(),
                         "a constant expression cannot modify an object "
                         "that is visible outside that {}",
                         "expression");
        return Optional<uint64_t>();
    case ExpressionKind::Assigned:
        return Optional<uint64_t>();
    /* a null pointer's value is the constant's; a qualification or void
       conversion keeps its operand's */
    case ExpressionKind::Conversion:
        /* /5.15: "a reinterpret_cast" is not a core constant expression */
        if (prvalue.written_cast() == WrittenCast::Reinterpret) {
            if (report == Report::Notes)
                context.note(prvalue.where(),
                             "{} is not allowed in a constant expression",
                             "reinterpret_cast");
            return Optional<uint64_t>();
        }
        switch (prvalue.conversion()) {
        case ConversionKind::ArrayToPointer:
        case ConversionKind::FunctionToPointer:
        case ConversionKind::DerivedToBase:
            return refuse(report, prvalue.where(), "expr.const",
                          "an address constant");
        /* (a void expression has no value to be constant) */
        case ConversionKind::ToVoid:
            return Optional<uint64_t>();
        /* [conv.prom], [conv.integral]/3, [conv.bool]/1, [conv.fpprom],
           [conv.double], [conv.fpint]: the value of the destination
           type */
        case ConversionKind::IntegralPromotion:
        case ConversionKind::Integral:
        case ConversionKind::Boolean:
        case ConversionKind::FloatingPromotion:
        case ConversionKind::FloatingConversion:
        case ConversionKind::FloatingIntegral: {
            auto operand = evaluate(prvalue.operand(), report);
            if (!operand || !*operand)
                return operand;
            OperationValue value = context.converted_value(
                **operand, prvalue.operand().type().representation(),
                prvalue.type().representation());
            /* [dcl.enum]/8: values of a negative one and one of 2^63 or
               more need M of 65 bits, which no 64-bit value models
               ([impl.clang]'s range wraps there): refused */
            if (auto e = prvalue.type().as_enumeration();
                e && !e->has_fixed_underlying_type() && e->value_bits() > 64)
                return refuse(report, prvalue.where(), "dcl.enum",
                              "a cast to an enumeration whose values need "
                              "more than 64 bits");
            if (value.fault == OperationFault::None &&
                !within_enumeration(prvalue, **operand, report))
                return Optional<uint64_t>();
            if (value.fault == OperationFault::None)
                return Optional<uint64_t>(value.value);
            if (value.fault == OperationFault::NotModelled)
                return refuse(report, prvalue.where(), "expr.const",
                              "a conversion to a type of more than 64 bits");
            if (report == Report::Notes)
                note_fault(prvalue, value, **operand);
            return Optional<uint64_t>();
        }
        case ConversionKind::NullPointer:
        case ConversionKind::PointerToVoid:
        case ConversionKind::Qualification:
        case ConversionKind::Identity:
        case ConversionKind::FunctionPointer:
            break;
        }
        return evaluate(prvalue.operand(), report);
    /* /11: an address of an object of static storage duration or of a
       function is a constant (addresses are not modelled yet) */
    case ExpressionKind::StringLiteral:
    case ExpressionKind::AddressOf:
        return refuse(report, prvalue.where(), "expr.const",
                      "an address constant");
    /* (a glvalue, never a prvalue) */
    case ExpressionKind::Indirection:
    case ExpressionKind::Member:
        return Optional<uint64_t>();
    case ExpressionKind::Unary: {
        auto operand = evaluate(prvalue.operand(), report);
        if (!operand || !*operand)
            return operand;
        OperationValue value =
            context.unary_value(prvalue.unary_operator(), **operand,
                                prvalue.type().representation());
        if (value.fault == OperationFault::None)
            return Optional<uint64_t>(value.value);
        if (value.fault == OperationFault::NotModelled)
            return refuse(report, prvalue.where(), "expr.const",
                          "an operation on a type of more than 64 bits");
        if (report == Report::Notes)
            note_fault(prvalue, value, 0);
        return Optional<uint64_t>();
    }
    /* /5.7: "an operation that would have undefined behavior as specified
       in [intro] through [cpp]" is not a core constant expression */
    case ExpressionKind::Binary: {
        auto left = evaluate(prvalue.left(), report);
        if (!left || !*left)
            return left;
        auto right = evaluate(prvalue.right(), report);
        if (!right || !*right)
            return right;
        OperationValue value = context.binary_value(
            prvalue.binary_operator(), **left,
            prvalue.left().type().unqualified().representation(), **right,
            prvalue.right().type().unqualified().representation());
        if (value.fault == OperationFault::None)
            return Optional<uint64_t>(value.value);
        if (value.fault == OperationFault::NotModelled)
            return refuse(report, prvalue.where(), "expr.const",
                          "an operation on a type of more than 64 bits");
        if (report == Report::Notes)
            note_fault(prvalue, value, **right);
        return Optional<uint64_t>();
    }
    /* [expr.log.and]/1: "the second operand is not evaluated if the first
       operand is false"; [expr.log.or]/1: "if the first operand evaluates
       to true" */
    case ExpressionKind::Logical: {
        auto left = evaluate(prvalue.left(), report);
        if (!left || !*left)
            return left;
        if ((**left != 0) != prvalue.is_logical_and())
            return Optional<uint64_t>(static_cast<uint64_t>(**left != 0));
        auto right = evaluate(prvalue.right(), report);
        if (!right || !*right)
            return right;
        return Optional<uint64_t>(static_cast<uint64_t>(**right != 0));
    }
    /* [expr.cond]/1: "only one of the second and third expressions is
       evaluated" */
    case ExpressionKind::Conditional: {
        if (!prvalue.is_prvalue() || prvalue.type().is_void())
            return refuse(report, prvalue.where(), "expr.const",
                          "a conditional glvalue");
        auto condition = evaluate(prvalue.condition(), report);
        if (!condition || !*condition)
            return condition;
        if (**condition)
            return evaluate(prvalue.if_true(), report);
        return evaluate(prvalue.if_false(), report);
    }
    /* [expr.comma]/1: the left operand, then the right's value (of a
       left operand that is not a prvalue, its evaluation is not modelled) */
    case ExpressionKind::Comma: {
        Expression left = prvalue.left();
        if (left.kind() == ExpressionKind::Conversion &&
            left.conversion() == ConversionKind::ToVoid)
            left = left.operand();
        if (!left.is_prvalue())
            return refuse(report, prvalue.where(), "expr.const",
                          "a comma operator of a glvalue operand");
        auto value = evaluate(left, report);
        if (!value || !*value)
            return value;
        return evaluate(prvalue.right(), report);
    }
    }
    return Optional<uint64_t>();
}

void InitializationRules::explain_not_constant(Expression prvalue,
                                               Type declared)
{
    variable_type = declared;
    (void)evaluate(prvalue, Report::Notes);
}

/* clang's notes of an operation that is no constant expression */
void InitializationRules::note_fault(Expression binary,
                                     const OperationValue &value,
                                     uint64_t right)
{
    Location at = binary.where();
    switch (value.fault) {
    case OperationFault::DivisionByZero:
        context.note(at, "division by zero");
        return;
    case OperationFault::Overflow:
        context.note(at,
                     "value {} is outside the range of representable values "
                     "of type '{}'",
                     value.exact, binary.type());
        return;
    case OperationFault::ShiftCountNegative:
        context.note(at, "negative shift count {}",
                     ModelInteger{.value = right, .is_signed = true});
        return;
    case OperationFault::ShiftCountTooLarge: {
        Type left = binary.left().type();
        context.note(at, "shift count {} >= width of type '{}' ({} bits)",
                     common::Int128{right}, left,
                     common::Int128{context.width(left.representation())});
        return;
    }
    /* (a conversion's: `right` is its operand's value, the type the
       declared one's, cv-qualifiers kept, as clang's) */
    case OperationFault::OutOfRange: {
        FundamentalType from = binary.operand().type().representation();
        Type shown = binary.type();
        if (variable_type && !binary.is_explicit())
            shown = *variable_type;
        context.note(at,
                     "value {} is outside the range of representable values "
                     "of type '{}'",
                     FloatingValue{.value = std::bit_cast<double>(right),
                                   .digits = note_digits(from)},
                     shown);
        return;
    }
    case OperationFault::NotANumber:
        context.note(at, "floating point arithmetic produces a NaN");
        return;
    case OperationFault::None:
    case OperationFault::NotModelled:
        return;
    }
}

/* clang's notes of a variable read that is no constant expression: why,
   at the read, then where the variable was declared */
void InitializationRules::note_read(Expression name, Variable variable,
                                    const char *pattern)
{
    context.note(name.where(), pattern, variable.name());
    context.note(variable.where(), "declared here");
}

/* clang's notes of a read of a variable that is not usable in constant
   expressions ([expr.const]/4) */
void InitializationRules::note_not_constant(Expression name, Variable variable)
{
    if (variable.type().is_volatile()) {
        context.note(name.where(),
                     "read of volatile-qualified type '{}' is not allowed in "
                     "a constant expression",
                     variable.type());
        return;
    }
    if (variable.scope().kind() == ScopeKind::FunctionParameters) {
        note_read(name, variable,
                  "function parameter '{}' with unknown value cannot be "
                  "used in a constant expression");
        return;
    }
    note_read(name, variable,
              "read of non-const variable '{}' is not allowed in a constant "
              "expression");
}

void InitializationRules::check_full_expression(Expression full)
{
    (void)warn_operations(full);
}

/* a post-order walk: each operation's operands' values once, so that the
   walk is linear in the expression (a variable's initializer is
   evaluate's, whose operations were checked with their own
   full-expression) */
Optional<uint64_t> InitializationRules::warn_operations(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
    case ExpressionKind::StringLiteral:
        return none_value;
    case ExpressionKind::Literal:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
        return e.value();
    case ExpressionKind::LvalueToRvalue:
        if (e.operand().kind() == ExpressionKind::Name) {
            auto value = evaluate(e, Report::Nothing);
            if (!value)
                return none_value;
            return *value;
        }
        (void)warn_operations(e.operand());
        return none_value;
    case ExpressionKind::Conversion: {
        auto operand = warn_operations(e.operand());
        if (!operand)
            return none_value;
        switch (e.conversion()) {
        case ConversionKind::IntegralPromotion:
        case ConversionKind::Integral:
        case ConversionKind::Boolean:
        case ConversionKind::FloatingPromotion:
        case ConversionKind::FloatingConversion:
        case ConversionKind::FloatingIntegral: {
            OperationValue value = context.converted_value(
                *operand, e.operand().type().representation(),
                e.type().representation());
            if (value.fault != OperationFault::None)
                return none_value;
            return value.value;
        }
        default:
            return none_value;
        }
    }
    case ExpressionKind::IndirectCall:
        (void)warn_operations(e.callee());
        for (Expression argument : e.arguments())
            (void)warn_operations(argument);
        return none_value;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
        if (e.kind() == ExpressionKind::MemberCall)
            (void)warn_operations(e.object_pointer());
        for (Expression argument : e.arguments())
            (void)warn_operations(argument);
        return none_value;
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Materialize:
        (void)warn_operations(e.operand());
        return none_value;
    case ExpressionKind::Member:
        (void)warn_operations(e.object());
        return none_value;
    case ExpressionKind::Name:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::This:
    case ExpressionKind::Assigned:
        return none_value;
    case ExpressionKind::Assignment:
        (void)warn_operations(e.assigned_object());
        (void)warn_operations(e.assigned_value());
        return none_value;
    case ExpressionKind::PostIncrement:
        (void)warn_operations(e.operand());
        return none_value;
    case ExpressionKind::Unary: {
        auto operand = warn_operations(e.operand());
        if (!operand)
            return none_value;
        OperationValue value = context.unary_value(e.unary_operator(), *operand,
                                                   e.type().representation());
        if (value.fault == OperationFault::None)
            return value.value;
        warn_fault(e, value, true);
        return none_value;
    }
    case ExpressionKind::Binary: {
        auto left = warn_operations(e.left());
        auto right = warn_operations(e.right());
        if (!right)
            return none_value;
        /* (a division's or a shift's fault is its right operand's alone:
           the left one's value stands in when it is not known) */
        uint64_t known = 0;
        if (left)
            known = *left;
        OperationValue value = context.binary_value(
            e.binary_operator(), known,
            e.left().type().unqualified().representation(), *right,
            e.right().type().unqualified().representation());
        if (value.fault == OperationFault::None) {
            if (!left)
                return none_value;
            return value.value;
        }
        warn_fault(e, value, static_cast<bool>(left));
        return none_value;
    }
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
        (void)warn_operations(e.left());
        (void)warn_operations(e.right());
        return none_value;
    case ExpressionKind::Conditional:
        (void)warn_operations(e.condition());
        (void)warn_operations(e.if_true());
        (void)warn_operations(e.if_false());
        return none_value;
    }
    return none_value;
}

/* clang's warnings, at the operator: -Wdivision-by-zero,
   -Wshift-count-negative, -Wshift-count-overflow, -Winteger-overflow
   (not of the least value divided by -1) */
void InitializationRules::warn_fault(Expression binary,
                                     const OperationValue &value,
                                     bool known_left)
{
    /* (clang warns of an integer operation's alone) */
    if (binary.type().is_floating_point())
        return;
    switch (value.fault) {
    case OperationFault::DivisionByZero:
        if (binary.binary_operator() == BinaryOperator::Remainder)
            context.warning(binary.where(), "division-by-zero",
                            "remainder by zero is undefined");
        else
            context.warning(binary.where(), "division-by-zero",
                            "division by zero is undefined");
        return;
    case OperationFault::ShiftCountNegative:
        context.warning(binary.where(), "shift-count-negative",
                        "shift count is negative");
        return;
    case OperationFault::ShiftCountTooLarge:
        context.warning(binary.where(), "shift-count-overflow",
                        "shift count >= width of type");
        return;
    case OperationFault::Overflow: {
        if (!known_left)
            return;
        if (binary.kind() == ExpressionKind::Binary &&
            (binary.binary_operator() == BinaryOperator::Divide ||
             binary.binary_operator() == BinaryOperator::Remainder))
            return;
        common::Int128 wrapped = value.value;
        if (context.is_signed(binary.type().representation()))
            wrapped = static_cast<int64_t>(value.value);
        context.warning(binary.where(), "integer-overflow",
                        "overflow in expression; result is {} with type '{}'",
                        GroupedInteger{.value = wrapped}, binary.type());
        return;
    }
    case OperationFault::OutOfRange:
    case OperationFault::NotANumber:
    case OperationFault::None:
    case OperationFault::NotModelled:
        return;
    }
}

} // namespace cplusplus::sema2
