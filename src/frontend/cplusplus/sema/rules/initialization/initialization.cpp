/*
 * initialization.cpp: [dcl.init] Initializers.
 */
module;

#include <array>
#include <math.h>
#include <ranges>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_initialization;
import :rules_template;
import :context;
import :rules_class;
import :rules_expression;
import :rules_conversion;
import :rules_overload;

extern "C++" {

namespace cplusplus::sema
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
            if (entity.default_member && !clause.is_token())
                expressions.initializes = {
                    .node = syntax::without_parentheses(clause).index(),
                    .destination = destination};
            auto value = expressions.operand_of_target(clause);
            if (!value)
                return value.failure();
            auto converted = copy_initialize(destination, *value);
            conversion_refused = !converted;
            return converted;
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
   types the value is then /17.9's, as by copy-initialization (but /17.8's
   std::nullptr_t to bool) */
Analysed<Expression>
InitializationRules::direct_initialize(Type destination,
                                       ParenthesizedInitializer list)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::parenthesized_initializer_items(list, &items);
    ScratchFrame<Expression> values(context.scratch);
    if (Checked analysed =
            ExpressionRules(context).call_arguments(items, &values);
        !analysed)
        return analysed.failure();
    /* (clang: a variable's or member's is at its name) */
    Location at = context.location(list);
    if (entity.kind == InitializedEntity::Kind::Variable && entity.written)
        at = context.location(entity.written);
    return direct_initialize(destination, at, values);
}

Analysed<Expression>
InitializationRules::direct_initialize(Type destination, Location at,
                                       const ScratchFrame<Expression> &values)
{
    if (destination.as_deduced_class()) {
        auto deduced = ClassDeduction(context).deduced(
            destination, at, values, ClassDeduction::Form::Direct);
        if (!deduced)
            return deduced.failure();
        if (!deduced->as_deduced_class())
            return direct_initialize(*deduced, at, values);
    }
    /* [temp.inst]/2: an object of the class is initialized */
    if (Checked made = complete(destination); !made)
        return made.failure();
    if (auto c = destination.element_type().as_class();
        c && c->lacks_subobject() &&
        entity.kind == InitializedEntity::Kind::Variable)
        return Failed{Failure::Diagnosed};
    /* [temp.dep.expr]: T(args) of a dependent T, made at instantiation */
    auto form = DependentConstruct::Parenthesized;
    if (entity.kind == InitializedEntity::Kind::Base)
        form = DependentConstruct::Subobject;
    if (*entity.cast)
        form = DependentConstruct::Cast;
    /* [temp.dep.expr]: T(args) of a dependent T, or of as many arguments as
       a pack has elements, made at instantiation; so the constructor of a
       class for a type-dependent argument */
    bool dependent = destination.is_dependent();
    bool of_class = destination.as_class().has_value();
    for (Expression value : values)
        dependent =
            dependent ||
            (of_class && (value.is_type_dependent() ||
                          ExpressionRules(context).converts_at_instantiation(
                              value.type(), destination))) ||
            (value.kind() == ExpressionKind::Dependent &&
             value.dependent_form() == DependentForm::Expansion);
    if (dependent)
        return ExpressionRules(context).made_dependent(
            at, DependentForm::Construct, static_cast<uint8_t>(form),
            values.span(), destination);
    /* /17.6.2: constructors are considered */
    if (auto c = destination.as_class()) {
        Restore<bool> directly(direct, true);
        return construct(entity.written, entity.place.value_or(at), *c, values);
    }
    /* /11: "An object whose initializer is an empty set of parentheses,
       i.e., (), shall be value-initialized." */
    if (values.empty())
        return value_initialize(destination, at);
    /* /17.5: "Otherwise, if the destination type is an array, the object
       is initialized as follows.  Let x1, ..., xk be the elements of the
       expression-list. ... the ith array element is copy-initialized with
       xi for each 1 <= i <= k, and value-initialized for each k < i <= n" */
    if (destination.as_array())
        return parenthesized_array(destination, at, values);
    if (values.size() != 1)
        return excess_elements(at);
    /* /17.1 is of the braced-init-list alone, which `int i({1})` is not */
    if (values[0].kind() == ExpressionKind::BracedList &&
        !destination.as_reference())
        return context.ill_formed(at, "dcl.init",
                                  "cannot initialize non-class type '{}' with "
                                  "a parenthesized initializer list",
                                  destination);
    /* [temp.dep.expr]: direct-initialized at instantiation too, where an
       explicit conversion function is a candidate ([over.match.conv]/1) */
    if (values[0].is_type_dependent() ||
        ExpressionRules(context).converts_at_instantiation(values[0].type(),
                                                           destination))
        return ExpressionRules(context).made_dependent(
            values[0].where(), DependentForm::Construct,
            static_cast<uint8_t>(form), values.span(), destination);
    Restore<bool> directly(direct, true);
    return copy_initialize(destination, values[0]);
}

/* (/17.5: a temporary bound to a reference element is not lifetime
   extended, and a narrowing conversion is no error, unlike a braced
   list's) */
/* [impl.clang]: the prvalue `value` of T as one of `atomic`, _Atomic(T) */
Analysed<Expression>
InitializationRules::made_atomic(Type atomic, Analysed<Expression> value)
{
    if (!value)
        return value;
    return Expression(new (context) ConversionExpression(
        *value, atomic.unqualified(), ConversionKind::ToAtomic));
}

/* [impl.clang]: an _Atomic(T) object initialized from an expression: from
   a prvalue of its type as it is, else from the value T is initialized
   with; an _Atomic class object is not copied */
Analysed<Expression>
InitializationRules::atomic_initialize(Type destination, Expression initializer)
{
    Type of = initializer.type();
    if (initializer.is_prvalue() &&
        of.unqualified() == destination.unqualified())
        return initializer;
    Type value = destination.atomic_value();
    /* [impl.clang]: nor a complex value converted to one */
    if ((value.as_class() && of.as_atomic()) ||
        (value.as_complex() && of.as_complex()))
        return no_conversion(destination, initializer);
    return made_atomic(destination, copy_initialize(value, initializer));
}

Analysed<Expression>
InitializationRules::parenthesized_array(Type type, Location at,
                                         const ScratchFrame<Expression> &values)
{
    ArrayType array = *type.as_array();
    if (array.is_variable())
        return context.not_yet(at, "ext:clang_vla",
                               "an initialized variable length array");
    if (values.size() == 1 && initializes_from_string(type, values[0]))
        return string_initialize(type, values[0]);
    Restore<bool> directly(direct, false);
    ScratchFrame<Expression> elements(context.scratch);
    Failures failures;
    for (Expression given : values) {
        if (array.has_bound() && elements.size() == array.bound())
            return context.ill_formed(given.where(), "dcl.init",
                                      "excess elements in array initializer");
        auto value = copy_initialize(array.element(), given);
        if (!value) {
            failures.add(value);
            if (!goes_on(value.failure()))
                return failures.failed();
        }
        /* (a failed one keeps its place among the bound's: the list is
           discarded) */
        if (value)
            elements.append(*value);
        else
            elements.append(given);
    }
    if (failures)
        return failures.failed();
    if (!array.has_bound())
        type = context.array_of(array.element(), elements.size());
    else if (elements.size() < array.bound()) {
        auto rest = value_initialize(array.element(), at);
        if (!rest)
            return rest.failure();
        elements.append(*rest);
    }
    return new (context) ArrayInitialization(at, type, elements, true);
}

/* /17.6.2.2: "Otherwise, if no constructor is viable, the destination type
   is an aggregate class, and the initializer is a parenthesized
   expression-list, the object is initialized as follows.  Let e1, ..., en
   be the elements of the aggregate ([dcl.init.aggr]).  Let x1, ..., xk be
   the elements of the expression-list.  If k is greater than n, the
   program is ill-formed.  The element ei is copy-initialized with xi for 1
   <= i <= k.  The remaining elements are initialized with their default
   member initializers, if any, and otherwise are value-initialized." */
Analysed<Expression> InitializationRules::parenthesized_aggregate(
    Class c, Location at, const ScratchFrame<Expression> &values)
{
    /* (copy-initialized, whatever initializes the aggregate) */
    Restore<bool> directly(direct, false);
    ScratchFrame<Declaration> elements(context.scratch);
    class_elements(c, &elements);
    /* [dcl.init.aggr]/19: "there shall not be more than one explicitly
       initialized element" */
    if (c.key() == ClassKey::Union)
        return parenthesized_union(c, at, elements, values);
    if (values.size() > elements.size() && c.lacks_subobject())
        return Failed{Failure::Diagnosed};
    /* (the cast's error, of what does not convert to the first element) */
    if (*entity.cast && values.size() == 1) {
        /* [impl.clang]: void of a call that names the place it is written at
           in a template waits for the instantiation */
        if (values[0].type().is_void() && values[0].is_value_dependent())
            return ExpressionRules(context).made_dependent(
                at, DependentForm::Construct,
                static_cast<uint8_t>(DependentConstruct::Cast), values.span(),
                Type::of_class(c));
        bool converts = !elements.empty();
        if (converts) {
            auto sequence = ConversionSequenceRules(context).implicit(
                values[0], element_type(elements[0]));
            if (!sequence)
                return sequence.failure();
            converts = sequence->form != ConversionSequence::Form::Bad;
        }
        if (!converts)
            return context.ill_formed(at, "expr.static.cast",
                                      "no matching conversion for {} from "
                                      "'{}' to '{}'",
                                      entity.cast, values[0].type(),
                                      Type::of_class(c));
    }
    if (values.size() > elements.size() && c.has_lost_members())
        return Failed{Failure::Diagnosed};
    if (values.size() > elements.size())
        return context.ill_formed(at, "dcl.init",
                                  "excess elements in struct initializer");
    ScratchFrame<Expression> listed(context.scratch);
    Failures failures;
    for (uint32_t i = 0; i < elements.size(); i++) {
        Type type = element_type(elements[i]);
        Analysed<Expression> value(Failed{Failure::Diagnosed});
        if (i < values.size()) {
            /* (a temporary bound to a member here lives to the end of the
               full-expression only: from_parentheses()) */
            Restore<InitializedEntity> element(
                entity, {.kind = InitializedEntity::Kind::Variable,
                         .place = values[i].where(),
                         .subobject = true});
            value = copy_initialize(type, values[i]);
        } else if (auto member = elements[i].as_data_member();
                   type.as_class() &&
                   !(member && member->has_default_initializer())) {
            value = value_initialize(type, at);
        } else {
            value = omitted_element(elements[i], at);
        }
        if (!value) {
            failures.add(value);
            if (!goes_on(value.failure()))
                return failures.failed();
            continue;
        }
        if (i < values.size() && fills_flexible(type, *value))
            return context.ill_formed(values[i].where(),
                                      "ext:gnu_zero_length_array",
                                      "initialization of flexible array "
                                      "member is not allowed");
        listed.append(*value);
    }
    if (failures)
        return failures.failed();
    return new (context) AggregateInitialization(at, c, listed, true);
}

Analysed<Expression> InitializationRules::parenthesized_union(
    Class c, Location at, const ScratchFrame<Declaration> &elements,
    const ScratchFrame<Expression> &values)
{
    if (values.size() > 1 || (values.size() == 1 && elements.empty()))
        return context.ill_formed(values[values.size() - 1].where(),
                                  "dcl.init.aggr",
                                  "excess elements in union initializer");
    DataMember member = *elements[0].as_data_member();
    auto value = copy_initialize(member.type(), values[0]);
    if (!value)
        return value.failure();
    ScratchFrame<Expression> listed(context.scratch);
    listed.append(*value);
    return new (context) AggregateInitialization(at, c, member, listed, true);
}

Checked InitializationRules::complete(Type type)
{
    type = type.element_type();
    return TemplateRules(context).complete(type);
}

/* [dcl.init]/8: "To value-initialize an object of type T means: ...
   otherwise, the object is zero-initialized"; /6: "if T is a scalar type
   ([basic.types]), the object is initialized to the value obtained by
   converting the integer literal 0 (zero) to T" */
Analysed<Expression> InitializationRules::of_type(Analysed<Expression> made,
                                                  Type type)
{
    if (!made || !type.as_class() || !type.qualifiers().any() ||
        !made->is_prvalue() || made->type() == type)
        return made;
    ScratchFrame<Expression> operands(context.scratch);
    for (Expression operand : made->operands())
        operands.append(operand);
    return context.rebuilt(*made, operands.span(), type, made->declaration());
}

/* [namespace.udecl]/16: `c`'s default constructor is a base's defaulted one,
   not a user-provided one ([dcl.init]/8) */
static bool inherits_defaulted_constructor(Class c)
{
    auto constructor = c.default_constructor();
    if (!constructor || !constructor->inherited_from())
        return false;
    return constructor->original_constructor()
        .object_class()
        ->default_constructor_is_implicit();
}

Analysed<Expression> InitializationRules::value_initialize(Type destination,
                                                           Location at)
{
    /* [temp.inst]/2: an object of the class is initialized */
    if (Checked made = TemplateRules(context).complete(destination); !made)
        return made.failure();
    if (destination.is_dependent()) {
        auto form = DependentConstruct::Parenthesized;
        if (entity.kind == InitializedEntity::Kind::Base)
            form = DependentConstruct::Subobject;
        if (*entity.cast)
            form = DependentConstruct::Cast;
        return ExpressionRules(context).made_dependent(
            at, DependentForm::Construct, static_cast<uint8_t>(form), {},
            destination);
    }
    /* [expr.type.conv]/2: "if the type is cv void and the initializer is ()
       or {} (after pack expansion, if any), the expression is a prvalue of
       the specified type that performs no initialization" */
    if (destination.is_void())
        return new (context)
            LiteralExpression(at, destination, 0, LiteralCategory::Initialized);
    if (destination.as_reference())
        return context.ill_formed(at, "dcl.init",
                                  "reference to type '{}' requires an "
                                  "initializer",
                                  destination.as_reference()->referred());
    /* /8.1: "if T is a (possibly cv-qualified) class type ... then the
       object is default-initialized" (or zero-initialized first) */
    if (auto c = destination.as_class()) {
        if (!destination.is_complete())
            return context.not_yet(at, "dcl.init",
                                   "value-initialization of an incomplete "
                                   "class");
        ScratchFrame<Expression> none(context.scratch);
        auto made = construct(entity.written, at, *c, none);
        if (!made || !inherits_defaulted_constructor(*c))
            return made;
        if (Checked used = use_default_constructor(*c, at); !used)
            return used.failure();
        return new (context) ValueInitialized(at, destination);
    }
    /* /8.2: "if T is an array type, then each element is
       value-initialized" */
    /* [expr.type.conv]/2: "for an expression of the form T(), T shall not be an
       array type" (clang's words) */
    if (destination.as_array() && *entity.cast)
        return context.ill_formed(at, "expr.type.conv",
                                  "array types cannot be value-initialized");
    if (auto array = destination.as_array()) {
        /* [ext:gnu_zero_length_array]: of a flexible array member, no
           element */
        if (!array->has_bound())
            return empty_array(array->element(), at);
        Type innermost = array->element().element_type();
        if (!innermost.as_class())
            return new (context) ValueInitialized(at, destination);
        auto element = value_initialize(array->element(), at);
        if (!element)
            return element.failure();
        ScratchFrame<Expression> elements(context.scratch);
        elements.append(*element);
        return new (context) ArrayInitialization(at, destination, elements);
    }
    Type type = destination.unqualified();
    if (auto atomic = type.as_atomic())
        return made_atomic(type, value_initialize(atomic->value(), at));
    /* [ext:gnu_vector_size], [ext:gnu_complex]: 0 in every lane or part */
    if (type.as_vector() || type.as_complex() || type.is_scalable())
        return new (context) ValueInitialized(at, type);
    if (Checked known = initializers_known(at, type); !known)
        return known.failure();
    if (type.as_pointer() || type.as_member_pointer() ||
        type.as_block_pointer()) {
        Expression zero = new (context)
            LiteralExpression(at, Type::fundamental(FundamentalType::Int), 0,
                              LiteralCategory::Integer);
        return new (context)
            ConversionExpression(zero, type, ConversionKind::NullPointer);
    }
    if (type == Type::fundamental(FundamentalType::StdNullptrT))
        return new (context)
            LiteralExpression(at, type, 0, LiteralCategory::Pointer);
    /* ([impl.clang]: the null reference, of WebAssembly's) */
    if (type.is_floating_point() || type.is_integral() ||
        type.is_enumeration() || type.is_externref())
        return new (context)
            LiteralExpression(at, type, 0, LiteralCategory::Initialized);
    /* [dcl.init]/6.1: "the object is initialized to the value obtained by
       converting the integer literal 0 (zero) to T" */
    if (type.is_enumeration())
        return new (context) ConversionExpression(
            new (context)
                LiteralExpression(at, Type::fundamental(FundamentalType::Int),
                                  0, LiteralCategory::Integer),
            type, ConversionKind::Integral, WrittenCast::Static);
    /* [dcl.init]/17.8's object, which no function is */
    if (type.as_function_type())
        return context.ill_formed(
            at, "dcl.init", "cannot create object of function type '{}'", type);
    return context.not_yet(at, "dcl.init", "value-initialization of this type");
}

/* clang: "excess elements in scalar initializer", at the declarator-id */
Failed InitializationRules::excess_elements(Location at)
{
    if (entity.written)
        at = context.location(entity.written);
    return context.ill_formed(at, "dcl.init",
                              "excess elements in scalar initializer");
}

static bool takes_embedded_byte(Expression source, FundamentalType to)
{
    return (to == FundamentalType::Char || to == FundamentalType::SignedChar) &&
           source.kind() == ExpressionKind::Literal &&
           source.literal_category() == LiteralCategory::Embedded;
}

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
    /* ([diff.cpp03.dcl.dcl]: narrowing is an error since C++11) */
    if (tried || !context.has(LanguageFeature::ListInitialization))
        return done;
    Type from_type = source.type().unqualified();
    Type to_type = destination.unqualified();
    Location at = source.where();
    if (from_type.as_pointer() || from_type.as_member_pointer() ||
        from_type.as_complex()) {
        if (to_type == Type::fundamental(FundamentalType::Bool)) {
            /* (the message names the type the clause has) */
            if (source.kind() == ExpressionKind::Conversion &&
                (source.conversion() == ConversionKind::ArrayToPointer ||
                 source.conversion() == ConversionKind::FunctionToPointer))
                from_type = source.operand().type();
            Checked reported =
                context.extension_error(at, "c++11-narrowing",
                                        "type '{}' cannot be narrowed to '{}' "
                                        "in initializer list",
                                        from_type, to_type);
            context.note(at, "insert an explicit cast to silence this {}",
                         "issue");
            return reported;
        }
        return done;
    }
    /* (an unscoped enumeration's values are those of its underlying type:
       [impl.clang], also where [dcl.enum]/8 gives it fewer) */
    auto enumeration = from_type.as_enumeration();
    if (enumeration && !enumeration->is_scoped()) {
        from_type = Type::fundamental(enumeration->underlying_type());
        /* ([conv.prom]/3: the type it promotes to has all its values, int
           those of one whose underlying type is unsigned) */
        if (to_type.is_arithmetic() &&
            enumeration->promotion_type() == to_type.fundamental_type())
            return done;
    }
    if (!from_type.is_arithmetic() || !to_type.is_arithmetic())
        return done;
    FundamentalType f = from_type.fundamental_type();
    from_type = source.type().unqualified();
    FundamentalType t = to_type.fundamental_type();
    if (from_type.is_floating_point() && to_type.is_integral()) {
        narrowed = true;
        Checked reported =
            context.extension_error(at, "c++11-narrowing",
                                    "type '{}' cannot be narrowed to '{}' in "
                                    "initializer list",
                                    from_type, to_type);
        context.note(at, "insert an explicit cast to silence this {}", "issue");
        return reported;
    }
    bool may_narrow = false;
    if (from_type.is_floating_point()) {
        /* [impl.clang]: __float128 to double or float is judged as long
           double's */
        may_narrow =
            ((f == FundamentalType::LongDouble ||
              f == FundamentalType::Float128) &&
             (t == FundamentalType::Float || t == FundamentalType::Double)) ||
            (f == FundamentalType::Float128 &&
             t == FundamentalType::LongDouble) ||
            (f == FundamentalType::Double && t == FundamentalType::Float) ||
            (is_half_format(t) && !is_half_format(f));
    } else if (to_type.is_floating_point()) {
        may_narrow = true;
    } else {
        unsigned wf = context.width(f);
        /* (CWG2627: a bit-field's values are those of its width) */
        if (source.kind() == ExpressionKind::LvalueToRvalue)
            if (auto field = designated_bit_field(source.operand());
                field && field->bit_width() < wf)
                wf = field->bit_width();
        may_narrow = !context.represents_all(t, f, wf);
    }
    /* [temp.dep.constexpr]: a value-dependent one's value is each
       specialization's to check */
    if (!may_narrow)
        return done;
    /* OPTIMIZATION: most are literals, whose value is there to see */
    if (source.kind() == ExpressionKind::Literal && from_type.is_integral() &&
        to_type.is_integral() && t != FundamentalType::Bool) {
        ConstantValue written = source.value();
        unsigned width = context.width(t);
        if (!written.high && width <= 64 && !(written.low >> (width - 1)))
            return done;
    }
    /* [impl.clang]: #embed's bytes are those of a char */
    if (takes_embedded_byte(source, t))
        return done;
    if (source.is_value_dependent())
        return done;
    constants.forget_refusals();
    auto value = constants.evaluate_operand(
        source, ConstantExpressionRules::Report::Nothing);
    if (!value)
        return value.failure();
    if (!*value) {
        /* (whether a call or an address is a constant expression is not
           analysed yet: no claim that it is none) */
        if (constants.refused_quietly())
            return context.not_yet(at, "dcl.init.list",
                                   "a narrowing check of a value whose "
                                   "constancy is not analysed");
        Checked reported = context.extension_error(
            at, "c++11-narrowing",
            "non-constant-expression cannot be narrowed "
            "from type '{}' to '{}' in initializer list",
            from_type, to_type);
        context.note(at, "insert an explicit cast to silence this {}", "issue");
        return reported;
    }
    ConstantValue v = **value;
    OperationValue converted = context.converted_value(v, f, t);
    bool narrows = false;
    if (from_type.is_floating_point()) {
        /* within the range: a finite value stays finite */
        narrows = !common::softfloat_is_infinity(context.binary128_of(v, f)) &&
                  common::softfloat_is_infinity(
                      context.binary128_of(converted.value, t));
    } else if (to_type.is_floating_point()) {
        OperationValue back = context.converted_value(converted.value, t, f);
        narrows = back.fault != OperationFault::None || !(back.value == v);
    } else {
        narrows = !context.same_number(v, f, converted.value, t);
    }
    if (!narrows)
        return done;
    Checked reported = done;
    narrowed = true;
    if (from_type.is_floating_point()) {
        /* (clang prints the double nearest) */
        double shown = common::softfloat_to_double(context.binary128_of(v, f));
        std::array<char, 40> printed{"INF"};
        if (isfinite(shown))
            snprintf(printed.data(), printed.size(), "%e", shown);
        else if (shown < 0)
            snprintf(printed.data(), printed.size(), "-INF");
        reported = context.extension_error(
            at, "c++11-narrowing",
            "constant expression evaluates to {} which "
            "cannot be narrowed to type '{}'",
            static_cast<const char *>(printed.data()), to_type);
    } else {
        reported = context.extension_error(
            at, "c++11-narrowing",
            "constant expression evaluates to {} which cannot be narrowed "
            "to type '{}'",
            context.shown_integer(v, f), to_type);
    }
    context.note(at, "insert an explicit cast to silence this {}", "issue");
    return reported;
}

/* [dcl.init]/17: "The semantics of initializers are as follows.  The
   destination type is the type of the object or reference being
   initialized and the source type is the type of the initializer
   expression." */
Analysed<Expression>
InitializationRules::copy_initialize(Type destination, Expression initializer)
{
    /* OPTIMIZATION: between arithmetic types only a standard conversion
       (17.9): what sets of functions, lists, classes and dependent types need
       is asked of the others */
    if (destination.is_arithmetic() && initializer.type().is_arithmetic() &&
        initializer.kind() != ExpressionKind::BracedList &&
        initializer.kind() != ExpressionKind::OverloadSet)
        return scalar_value(destination, initializer);
    /* (... and between pointers of one type, none) */
    if (destination.stored().compound_record() &&
        destination.stored().compound_record() ==
            initializer.type().stored().compound_record() &&
        destination.as_pointer() && !destination.is_dependent()) {
        if (initializer.is_prvalue())
            return initializer;
        return value_read(initializer);
    }
    /* [over.over]/1: the target "can be: an object or reference being
       initialized" */
    if (OverloadedAddress::to_resolve(initializer, destination)) {
        auto chosen =
            OverloadedAddress(context).resolved(initializer, destination);
        if (!chosen)
            return chosen.failure();
        initializer = *chosen;
    }
    if (initializer.kind() == ExpressionKind::BracedList) {
        if (entity.kind == InitializedEntity::Kind::Argument ||
            entity.kind == InitializedEntity::Kind::ConstructorArgument)
            braced_scalar(destination, initializer);
        return list_initialize(destination, initializer, true);
    }
    if (destination.as_deduced_class()) {
        auto deduced = ClassDeduction(context).deduced(
            destination, entity_place(initializer), initializer,
            ClassDeduction::Form::Copy);
        if (!deduced)
            return deduced.failure();
        if (!deduced->as_deduced_class())
            return copy_initialize(*deduced, initializer);
    }
    /* [temp.inst]/2: the classes the conversion inspects */
    if (Checked made = ConversionSequenceRules(context).complete_inspected(
            initializer.type(), destination, initializer.where());
        !made)
        return made.failure();

    /* [temp.dep.expr]: the destination or the source decided at
       instantiation */
    if (destination.is_dependent() || initializer.is_type_dependent() ||
        ExpressionRules(context).converts_at_instantiation(initializer.type(),
                                                           destination)) {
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
    if (destination.as_atomic())
        return atomic_initialize(destination, initializer);
    /* 17.9: "Otherwise, the initial value of the object being initialized
       is the (possibly converted) value of the initializer expression.  A
       standard conversion sequence ([conv]) will be used, if necessary, to
       convert the initializer expression to the cv-unqualified version of
       the destination type" */
    /* 17.3: "Otherwise, if the destination type is an array of characters,
       ... and the initializer is a string-literal, see
       [dcl.init.string]"; an array prvalue of the type, made by the rules
       (a value-initialized member), initializes it as it is */
    if (initializes_from_string(destination, initializer))
        return string_initialize(destination, initializer);
    if (destination.as_array()) {
        if (initializer.is_prvalue() &&
            context.unqualified(initializer.type()) ==
                context.unqualified(destination))
            return initializer;
        return context.ill_formed(entity_place(initializer), "dcl.init",
                                  "array initializer must be an initializer "
                                  "list");
    }
    /* [conv.array]/1: an array as a value is converted to a pointer to its
       first element */
    Type source = initializer.type();
    /* [conv.array], [conv.func]: an array or a function is no value of
       its own type: a pointer, or nothing ([dcl.init]/17.9) */
    if (source.as_array() || source.as_function_type()) {
        if (auto pointer = destination.as_pointer())
            return pointer_conversion(destination, *pointer, initializer);
        if (auto c = destination.as_class())
            return user_converted(*c, destination, initializer);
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
        if (!SpecialMemberRules(context).is_plain(base))
            return class_copy(base, initializer);
        if (Checked checked =
                base_conversion(initializer.where(), derived, base);
            !checked)
            return checked.failure();
        if (initializer.is_prvalue())
            initializer = new (context) Materialize(initializer);
        return class_copy(base, new (context) BaseSubobject(initializer, base));
    }
    if (auto c = destination.as_class();
        c && !(source.unqualified() == destination.unqualified()))
        return user_converted(*c, destination, initializer);
    if (source.as_class() && !destination.as_class())
        return converted_by_function(destination, initializer);
    if (!(source.unqualified() == destination.unqualified())) {
        if (auto pointer = destination.as_pointer())
            return pointer_conversion(destination, *pointer, initializer);
        if (destination.as_member_pointer())
            return member_pointer_conversion(destination, initializer);
        return converted_value(destination, initializer);
    }
    if (auto c = initializer.type().as_class()) {
        if (initializer.is_prvalue())
            return from_prvalue(*c, initializer);
        return class_copy(*c, initializer);
    }
    if (initializer.is_prvalue())
        return initializer;
    return value_read(initializer);
}

/* a glvalue's value */
Analysed<Expression> InitializationRules::value_read(Expression glvalue)
{
    /* (only these two are read through; asked here, the common conversion
       costs one call less) */
    ExpressionKind kind = glvalue.kind();
    if (kind == ExpressionKind::Conditional || kind == ExpressionKind::Comma)
        return prvalue(glvalue);
    return new (context) LvalueToRvalue{glvalue};
}

Analysed<Expression> InitializationRules::scalar_value(Type destination,
                                                       Expression initializer)
{
    if (!(initializer.type().unqualified() == destination.unqualified()))
        return converted_value(destination, initializer);
    if (initializer.is_prvalue())
        return initializer;
    return value_read(initializer);
}

Analysed<Expression> InitializationRules::array_copied(Location at, Type type,
                                                       Expression source,
                                                       bool converts)
{
    Restore<bool> copies(converting, converts);
    return elements_copied(at, type, source, 0, dimensions_of(type));
}

Analysed<Expression>
InitializationRules::elements_copied(Location at, Type type, Expression source,
                                     uint32_t level, uint32_t loops)
{
    Expression from = element_at_depth(context, source, level, loops);
    if (level == loops) {
        if (!from.type().as_class())
            return copy_initialize(type, from);
        ScratchFrame<Expression> one(context.scratch);
        one.append(from);
        return construct(SyntaxElement(), at, *from.type().as_class(), one);
    }
    auto element = elements_copied(at, type.as_array()->element(), source,
                                   level + 1, loops);
    if (!element)
        return element;
    ScratchFrame<Expression> elements(context.scratch);
    elements.append(*element);
    return Expression(new (context) ArrayInitialization(at, type, elements));
}

/* [dcl.init]/17.6.2: an object of class `c` copied from an object of it or
   of a derived class by the constructor overload resolution chooses; of a
   plain class, the object's bytes, modelled as the glvalue's value.  (An
   implicit constructor's const X& does not bind to a volatile glvalue:
   construct says so) */
Analysed<Expression> InitializationRules::class_copy(Class c, Expression from)
{
    if (c.is_pattern())
        return ExpressionRules(context).made_dependent(
            from.where(), DependentForm::Initialize,
            static_cast<uint8_t>(entity.kind),
            CheckedSpan<const Expression>(&from, 1), Type::of_class(c));
    /* [temp.inst]/2: its constructors decide whether it is plain, and a glvalue
       of the class did not need it complete */
    if (Checked made = TemplateRules(context).complete(c); !made)
        return made.failure();
    if (SpecialMemberRules(context).is_plain(c) && !from.type().is_volatile() &&
        !from.type().qualifiers().space)
        return new (context) LvalueToRvalue{from};
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(from);
    Location at = from.where();
    if (entity.written || entity.place)
        at = entity_place(from);
    Restore<bool> copies(converting, true);
    if (entity.kind != InitializedEntity::Kind::Argument &&
        entity.kind != InitializedEntity::Kind::ConstructorArgument)
        return construct(entity.written, at, c, arguments);
    Type copied = Type::of_class(c);
    for (Type outer : context.parameter_copies)
        if (outer == copied)
            return context.ill_formed(at, "over.match.viable",
                                      "no matching constructor for "
                                      "initialization of '{}'",
                                      copied);
    context.parameter_copies.append(copied);
    auto made = construct(entity.written, at, c, arguments);
    context.parameter_copies.truncate(context.parameter_copies.size() - 1);
    return made;
}

/* [dcl.init]/17.6.1: "the initializer expression is used to initialize the
   destination object".  Before C++17 `made` is a temporary that is copied or
   moved, which an implementation may leave out (C++14's text of
   [class.copy.elision]/1): -fno-elide-constructors says not to.  CWG2403: what
   makes a complete object may not make a base, whose tail others' members are
   in: clang copies */
Analysed<Expression> InitializationRules::from_prvalue(Class c, Expression made)
{
    const bool in_place = entity.kind != InitializedEntity::Kind::Base &&
                          (context.elides_copies() ||
                           context.has(LanguageFeature::GuaranteedCopyElision));
    if (in_place || SpecialMemberRules(context).is_plain(c))
        return made;
    return class_copy(c, new (context) Materialize(made));
}

/* the variable of automatic storage duration that the operand of a return
   statement names, [class.copy.elision]/3: "an implicitly movable entity is
   a variable of automatic storage duration that is either a non-volatile
   object or an rvalue reference to a non-volatile object type" */
bool InitializationRules::is_implicitly_movable(Expression operand)
{
    if (operand.kind() != ExpressionKind::Name || !operand.is_lvalue())
        return false;
    auto v = operand.declaration()->as_variable();
    if (!v || v->storage_duration() != StorageDuration::Automatic)
        return false;
    /* ([dcl.struct.bind]: a structured binding is no variable, but a name of
       part of one, which may be anyone's) */
    if (v->binding())
        return false;
    if (auto reference = v->type().as_reference())
        return !reference->is_lvalue() &&
               !reference->referred().as_function_type() &&
               !reference->referred().is_volatile();
    return !v->type().is_volatile();
}

Expression InitializationRules::moved(Context &context, Expression operand)
{
    return new (context) GlvalueCast(
        operand.where(), operand, operand.type(), ValueCategory::Xvalue,
        ConversionKind::Identity, WrittenCast::Implicit);
}

/* [except.spec]/6: whether the call of a trivial copy or move member stays one
   in an unevaluated operand: a noexcept-expression asks for the exception
   specification it was defaulted with */
bool InitializationRules::call_measured(Function trivial) const
{
    ParameterList parameters = trivial.parameters();
    return context.within.unevaluated && parameters.noexcept_written() &&
           (parameters.exception_state() != ExceptionState::Known ||
            !parameters.non_throwing());
}

/* [impl.clang]: before C++11 an implicit move is made only by a constructor
   that takes an rvalue reference (a trivial one, the bytes, by any) */
static bool takes_rvalue(Expression copied)
{
    if (copied.kind() != ExpressionKind::Construct)
        return true;
    ParameterList parameters = copied.called().parameters();
    if (parameters.empty())
        return false;
    auto reference = (*parameters.begin()).type.as_reference();
    return reference && !reference->is_lvalue();
}

/* [stmt.return]/2, [class.copy.elision]/3: an implicitly movable entity
   returned by value: "overload resolution to select the constructor for the
   copy ... is first performed as if the expression or operand were an
   rvalue.  If the first overload resolution fails or was not performed,
   overload resolution is performed again, considering the expression or
   operand as an lvalue." */
Analysed<Expression> InitializationRules::returned_value(Type returns,
                                                         Expression operand)
{
    auto of = returns.as_class();
    auto named = operand.type().as_class();
    /* (a reference to the current instantiation is bound when it is made) */
    if (returns.is_dependent() || operand.is_type_dependent() ||
        (of && of->is_pattern()) || (named && named->is_pattern()))
        return copy_initialize(returns, operand);
    /* [temp.inst]/2: its constructors are asked about below */
    if (Checked made = complete(returns); !made)
        return made.failure();
    if (!is_implicitly_movable(operand))
        return copy_initialize(returns, operand);
    /* [class.copy.elision]/3 (C++23, P2266R3): an xvalue, whatever the
       result's type, and no second resolution */
    if (context.has(LanguageFeature::SimplerImplicitMove))
        return copy_initialize(returns, moved(context, operand));
    auto from = operand.type().as_class();
    /* (a plain class's object is its bytes either way) */
    bool same = from && of && *from == *of;
    if (of && !(same && SpecialMemberRules(context).is_plain(*from))) {
        Expression xvalue = moved(context, operand);
        /* ("If the first overload resolution fails": one that chose a deleted
           or an inaccessible function did not) */
        bool deleted = false;
        bool moves = true;
        auto made = well_formed(context, [&] {
            Diagnostics::Trap trap(context);
            auto result = copy_initialize(returns, xvalue);
            deleted = trap.chose_deleted();
            if (result && !context.has(LanguageFeature::RvalueReferences))
                moves = takes_rvalue(*result);
            return result;
        });
        if (!made)
            return made.failure();
        if ((*made && moves) || deleted)
            operand = xvalue;
    }
    return copy_initialize(returns, operand);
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
    if (destination.as_class())
        return context.not_yet(initializer.where(), "dcl.init",
                               "a conversion to or from a class type");
    auto value = pointer_value(initializer);
    if (!value)
        return value.failure();
    /* [conv.ptr]/1: "A null pointer constant of integral type can be
       converted to std::nullptr_t." */
    if (destination.unqualified() ==
            Type::fundamental(FundamentalType::StdNullptrT) &&
        value->type().is_integral() && value->is_null_pointer_constant())
        return new (context) ConversionExpression(
            *value, destination.unqualified(), ConversionKind::NullPointer);
    /* [dcl.init]/17.8: std::nullptr_t to bool, which only
       direct-initialization allows */
    if (direct &&
        destination.unqualified() == Type::fundamental(FundamentalType::Bool) &&
        value->type().fundamental_type() == FundamentalType::StdNullptrT) {
        context.warning(initializer.where(), "null-conversion",
                        "implicit conversion of nullptr constant to 'bool'");
        return new (context) ConversionExpression(
            *value, destination.unqualified(), ConversionKind::Boolean);
    }
    if (destination.as_vector() || value->type().as_vector() ||
        destination.as_block_pointer()) {
        ConversionRules conversions(context);
        auto classified = conversions.sequence(*value, destination);
        if (!classified)
            return classified.failure();
        if (!*classified)
            return no_conversion(destination, initializer);
        return conversions.apply(*value, destination, **classified);
    }
    auto converted = ConversionRules(context).arithmetic(*value, destination);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return no_conversion(destination, initializer);
    warn_changed_value(destination, initializer, **converted);
    return **converted;
}

Failed drops_qualifiers(Context &context, Location at, const char *subclause,
                        Type referred, Type value)
{
    CvQualifiers to = referred.qualifiers(), from = value.qualifiers();
    CvQualifiers dropped{.const_ = from.const_ && !to.const_,
                         .volatile_ = from.volatile_ && !to.volatile_};
    const char *noun = "qualifier";
    if (dropped.const_ && dropped.volatile_)
        noun = "qualifiers";
    return context.ill_formed(at, subclause,
                              "binding reference of type '{}' to value of "
                              "type '{}' drops '{}' {}",
                              referred, value, cv_spelling(dropped), noun);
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
    /* (no overload resolution is asked of the only member function) */
    bool argument =
        entity.kind == InitializedEntity::Kind::Argument && !entity.of_member;
    if (argument && !entity.written)
        return context.ill_formed(*entity.place, "over.match.viable",
                                  "no matching function for call");
    if (argument)
        return context.ill_formed(entity.written, "over.match.viable",
                                  "no matching function for call to '{}'",
                                  context.name(entity.written));
    if (entity.kind == InitializedEntity::Kind::ConstructorArgument)
        return context.ill_formed(
            entity_place(initializer), "over.match.viable",
            "no matching constructor for "
            "initialization of {}",
            WrittenType(context, *entity.constructed).text());
    if (entity.kind == InitializedEntity::Kind::Assignment)
        return incompatible_assignment(destination, initializer);
    /* (a class that lost members may have lost its conversion functions) */
    if (auto from = initializer.type().as_class();
        from && from->has_lost_members())
        return Failed{Failure::Diagnosed};
    Location at = initializer.where();
    const char *object = "return object";
    if (entity.kind != InitializedEntity::Kind::Return && !entity.of_member) {
        at = entity_place(initializer);
        object = "a variable";
    }
    if (entity.kind == InitializedEntity::Kind::Parameter || entity.of_member)
        object = "a parameter";
    if (entity.subobject)
        object = "a member subobject";
    /* [dcl.init]/17.7 */
    bool of_class = destination.as_class() || initializer.type().as_class();
    if (of_class && entity.kind == InitializedEntity::Kind::Return)
        return context.ill_formed(at, "dcl.init",
                                  "no viable conversion from returned value of "
                                  "type '{}' to function return type '{}'",
                                  initializer.type(), destination);
    /* /17.6.2: direct-initialization calls a constructor */
    if (direct && !of_reference && destination.as_class() && !*entity.cast)
        return context.ill_formed(
            at, "over.match.viable",
            "no matching constructor for initialization of '{}'",
            destination.unqualified());
    if (of_class)
        return context.ill_formed(at, "dcl.init",
                                  "no viable conversion from '{}' to '{}'",
                                  initializer.type(), destination);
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
    if (destination.changes_width(source))
        return context.not_yet(initializer.where(),
                               "ext:microsoft_calling_convention",
                               "a conversion of a __ptr32 pointer");
    const char *pattern = "assigning to '{}' from incompatible type '{}'";
    if (to && from && !from->pointee().is_void()) {
        pattern = "incompatible pointer types assigning to '{}' from '{}'";
        if (context.unqualified(to->pointee()) ==
            context.unqualified(from->pointee()))
            pattern = "assigning to '{}' from '{}' discards qualifiers";
    } else if (to && source.is_integral()) {
        pattern = "incompatible integer to pointer conversion assigning to "
                  "'{}' from '{}'";
    } else if (from && destination.is_integral()) {
        pattern = "incompatible pointer to integer conversion assigning to "
                  "'{}' from '{}'";
        if (context.unqualified(from->pointee()) == destination.unqualified())
            pattern = "incompatible pointer to integer conversion assigning "
                      "to '{}' from '{}'; dereference with *";
    }
    return context.ill_formed(initializer.where(), "expr.ass", pattern,
                              destination, source);
}

/* the function type a type is or points to */
/* [impl.clang] the significant digits clang prints of a float's or a
   double's value, p the bits of its significand: in a note, APFloat's
   default (rules/expression/constant-expression.cpp), and in a
   -Wliteral-conversion warning ((p * 59 + 195) / 196) */
static unsigned significand_bits(FundamentalType type)
{
    if (type == FundamentalType::Float)
        return 24;
    return 53;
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

/* whether `width` bits hold `value`, one of a signed or an unsigned type */
static bool keeps_low_bits(ConstantValue value, bool is_signed, uint32_t width)
{
    if (is_signed)
        return static_cast<common::Int128>(value.bits()) < 0 &&
               ~value.bits() >> (width - 1) == 0;
    return value.bits() >> width == 0;
}

/* [impl.clang] -Wconstant-conversion: clang warns when an integral
   conversion ([conv.integral]) to a narrower type changes a constant's
   value (not a conversion to bool, [conv.bool]; a change of sign at the
   same width is -Wsign-conversion's, which is off by default) */
void InitializationRules::warn_changed_value(Type destination,
                                             Expression initializer,
                                             Expression converted)
{
    /* (a conversion written in the initializer, a cast, warns of
       nothing) */
    if (converted == initializer ||
        converted.kind() != ExpressionKind::Conversion)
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
        auto known = constants.evaluate(
            converted.operand(), ConstantExpressionRules::Report::Nothing);
        if (!known || !*known)
            return;
        FundamentalType from = converted.operand().type().representation();
        FundamentalType wide = FundamentalType::UnsignedInt128;
        if (context.is_signed(from))
            wide = FundamentalType::Int128;
        OperationValue value = context.converted_value(
            **known, from, converted.type().representation());
        OperationValue after = context.converted_value(
            value.value, converted.type().representation(), wide);
        if (after.fault != OperationFault::None ||
            context.same_number(**known, from, after.value, wide))
            return;
        context.warning(converted.operand().where(),
                        "implicit-const-int-float-conversion",
                        "implicit conversion from '{}' to '{}' changes value "
                        "from {} to {}",
                        initializer.type(), destination.unqualified(),
                        context.shown_integer(**known, from),
                        context.shown_integer(after.value, wide));
        return;
    }
    if (converted.conversion() != ConversionKind::Integral ||
        entity.constant_context || context.nesting.discarded)
        return;
    FundamentalType from = converted.operand().type().representation();
    FundamentalType to = converted.type().representation();
    if (context.width(to) >= context.width(from))
        return;
    auto known = constants.evaluate(converted.operand(),
                                    ConstantExpressionRules::Report::Nothing);
    if (!known || !*known)
        return;
    ConstantValue before = **known;
    ConstantValue after = context.converted_value(before, from, to).value;
    bool to_signed = context.is_signed(to);
    if (context.same_number(before, from, after, to) ||
        takes_embedded_byte(converted.operand(), to))
        return;
    /* (clang takes 0xff and 0377 for the bits of a narrower type) */
    if (converted.operand().kind() == ExpressionKind::Literal && to_signed &&
        context.writes_bits(converted.operand().where()) &&
        !(before.bits() >> context.width(to)))
        return;
    /* (nor of a change of the sign alone, which -Wsign-conversion is for:
       of a negative value `to`'s width holds, and an unsigned one) */
    ConstantValue extended =
        context.converted_value(before, from, FundamentalType::Int128).value;
    if (keeps_low_bits(extended, context.is_signed(from), context.width(to)))
        return;
    context.warning(initializer.where(), "constant-conversion",
                    "implicit conversion from '{}' to '{}' changes value "
                    "from {} to {}",
                    initializer.type(), destination,
                    context.shown_integer(before, from),
                    context.shown_integer(after, to));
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
    auto known =
        constants.evaluate(source, ConstantExpressionRules::Report::Nothing);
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
    double before =
        common::softfloat_to_double(context.binary128_of(**known, from));
    double after = common::softfloat_to_double(context.binary128_of(
        context.converted_value(value.value, to, from).value, from));
    if (before == after)
        return;
    const char *pattern =
        "implicit conversion from '{}' to '{}' changes value from {} to {}";
    FloatingValue shown{.value = before, .digits = warning_digits(from)};
    if (to == FundamentalType::Bool) {
        const char *truth = "true";
        if (value.value == ConstantValue{})
            truth = "false";
        context.warning(source.where(), "literal-conversion", pattern,
                        source.type(), destination.unqualified(), shown, truth);
        return;
    }
    context.warning(source.where(), "literal-conversion", pattern,
                    source.type(), destination.unqualified(), shown,
                    context.shown_integer(value.value, to));
}

/* [conv.lval]/1: the prvalue of `e` (a class type's is a copy,
   [class.copy.ctor]) */
Analysed<Expression> InitializationRules::prvalue(Expression e)
{
    if (e.is_prvalue())
        return e;
    if (auto c = e.type().as_class())
        return class_copy(*c, e);
    /* [basic.def.odr]/5: the conversion applied to a conditional is its
       operands', so that one that names a constant does not odr-use it,
       and a bit-field is read as the operand chosen is */
    ExpressionKind kind = e.kind();
    if (kind == ExpressionKind::Conditional) {
        std::array arms = {e.if_true(), e.if_false()};
        for (Expression &arm : arms) {
            if (arm.kind() == ExpressionKind::Throw)
                continue;
            auto read = prvalue(arm);
            if (!read)
                return read.failure();
            arm = *read;
        }
        return Expression(new (context) ConditionalChoice(
            e.where(), e.condition(), arms[0], arms[1],
            context.unqualified(e.type().loaded_type()), ValueCategory::Prvalue,
            e.common_operand()));
    }
    /* (a comma's right operand may be such a conditional: the read is
       through both) */
    if (kind == ExpressionKind::Comma && designates_bit_field(e) &&
        !designated_bit_field(e)) {
        auto right = prvalue(e.right());
        if (!right)
            return right;
        return Expression(new (context)
                              CommaResult(e.where(), e.left(), *right));
    }
    return new (context) LvalueToRvalue{e};
}

/* [conv.array]/1: "An lvalue or rvalue of type 'array of N T' or 'array
   of unknown bound of T' can be converted to a prvalue of type 'pointer
   to T'"; [conv.func]/1: "An lvalue of function type T can be converted
   to a prvalue of type 'pointer to T'"; another operand's prvalue */
Analysed<Expression> InitializationRules::pointer_value(Expression e)
{
    /* ([class.temporary]/2: "when performing an array-to-pointer
       conversion or subscripting on an array prvalue") */
    if (e.type().as_array() && e.is_prvalue())
        e = new (context) Materialize(e);
    if (auto array = e.type().as_array())
        return new (context)
            ConversionExpression(e, context.pointer_to(array->element()),
                                 ConversionKind::ArrayToPointer);
    if (Checked used = ExpressionRules(context).not_member_function(e); !used)
        return used.failure();
    if (e.type().as_function_type()) {
        constants.addressed(e);
        return new (context) ConversionExpression(
            e, context.pointer_to(e.type()), ConversionKind::FunctionToPointer);
    }
    return prvalue(e);
}

/* [conv.ptr]/3: "If B is an inaccessible ([class.access]) or ambiguous
   ([class.member.lookup]) base class of D, a program that necessitates
   this conversion is ill-formed."; [dcl.init.ref]/4 the same of a
   reference's binding: of the conversion a program necessitates, not of
   one overload resolution only ranks */
Checked InitializationRules::base_conversion(Location at, Class derived,
                                             Class base, bool accessible)
{
    if (derived.find_base(base).count > 1)
        return context.ill_formed(at, "conv.ptr",
                                  "ambiguous conversion from derived class "
                                  "'{}' to base class '{}'",
                                  Type::of_class(derived),
                                  Type::of_class(base));
    if (!accessible)
        return done;
    return AccessRules(context).base_accessible(at, derived, base);
}

/* [conv.mem]/2, [expr.static.cast]/12: the same between the pointers to
   members of the two classes, which no virtual base class allows (clang's
   words) */
Checked InitializationRules::member_base_conversion(Location at, Class from,
                                                    Class to, bool accessible)
{
    Class derived = to;
    Class base = from;
    if (from.derives_from(to)) {
        derived = from;
        base = to;
    }
    if (auto shared = derived.find_base(base).virtual_base)
        return context.ill_formed(
            at, "conv.mem",
            "conversion from pointer to member of class '{}' to pointer to "
            "member of class '{}' via virtual base '{}' is not allowed",
            Type::of_class(from), Type::of_class(to),
            context.declaration(*shared).name());
    return base_conversion(at, derived, base, accessible);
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
    if (source.as_atomic() && !initializer.is_prvalue())
        source = source.loaded_type();
    /* [conv.ptr]/1: "A null pointer constant can be converted to a pointer
       type; the result is the null pointer value of that type" */
    bool nullptr_type =
        source.fundamental_type() == FundamentalType::StdNullptrT;
    if (nullptr_type || initializer.is_null_pointer_constant()) {
        /* (an object of std::nullptr_t is read, [conv.lval]) */
        auto null = prvalue(initializer);
        if (!null)
            return null.failure();
        return new (context) ConversionExpression(*null, destination,
                                                  ConversionKind::NullPointer);
    }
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
    /* [ext:clang_blocks]: a block pointer to a pointer to void */
    if (source.as_block_pointer() && pointer.pointee().is_void()) {
        auto block = prvalue(initializer);
        if (!block)
            return block.failure();
        return new (context) ConversionExpression(
            *block, destination, ConversionKind::PointerToVoid);
    }
    if (!from) {
        /* [conv]/1: no standard conversion makes a pointer of an integer
           other than a null pointer constant, of a floating-point type, of
           bool or of std::nullptr_t's other prvalues */
        return no_conversion(declared, written);
    }
    auto value = prvalue(initializer);
    if (!value)
        return value.failure();
    if (writable_string(written, destination)) {
        string_made_writable(written.where(), declared);
        return new (context) ConversionExpression(
            *value, destination, ConversionKind::Qualification);
    }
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

/* [impl.clang] -Wwritable-strings: a string literal converted to `to`, a
   pointer to its character type without const */
void InitializationRules::string_made_writable(Location at, Type to)
{
    context.extension_warning(
        at, "writable-strings",
        "ISO C++11 does not allow conversion from string literal to '{}'",
        to.unqualified());
}

/* [conv.mem], [conv.qual], [conv.fctptr]: a pointer to member initialized
   by a standard conversion sequence */
Analysed<Expression>
InitializationRules::member_pointer_conversion(Type declared,
                                               Expression initializer)
{
    Type destination = declared.unqualified();
    auto value = prvalue(initializer);
    if (!value)
        return value.failure();
    auto classified = ConversionRules(context).classify_member_pointer(
        *value, value->type(), destination);
    if (!classified)
        return classified.failure();
    if (!*classified)
        return no_conversion(declared, initializer);
    ConversionKind kind = (*classified)->operation;
    if (kind == ConversionKind::Identity)
        return *value;
    /* [conv.mem]/2: "If B is an inaccessible ([class.access]), ambiguous
       ([class.member.lookup]), or virtual ([class.mi]) base class of D, or
       a base class of a virtual base class of D, a program that
       necessitates this conversion is ill-formed." */
    if (kind == ConversionKind::MemberOfBase) {
        auto base = value->type().as_member_pointer()->class_type().as_class();
        auto derived = destination.as_member_pointer()->class_type().as_class();
        if (Checked checked =
                member_base_conversion(initializer.where(), *base, *derived);
            !checked)
            return checked.failure();
    }
    return new (context) ConversionExpression(*value, destination, kind);
}

/* 5.2's error, as clang words it: of an lvalue of a related type the
   qualifiers it would drop */
Failed InitializationRules::unbound_reference(Type t1, Expression initializer,
                                              bool related)
{
    Location at = entity_place(initializer);
    Type t2 = initializer.type();
    bool lvalue = initializer.category() == ValueCategory::Lvalue;
    CvQualifiers cv1 = t1.qualifiers();
    CvQualifiers cv2 = t2.qualifiers();
    if (related && cv1.space != cv2.space)
        return context.ill_formed(at, "ext:clang_address_space",
                                  "binding reference of type '{}' to value "
                                  "of type '{}' changes address space",
                                  t1, t2);
    if (lvalue && related) {
        bool const_ = cv2.const_ && !cv1.const_;
        bool volatile_ = cv2.volatile_ && !cv1.volatile_;
        const char *dropped = "";
        if (const_ && volatile_)
            dropped = "'const volatile' qualifiers";
        else if (const_)
            dropped = "'const' qualifier";
        else if (volatile_)
            dropped = "'volatile' qualifier";
        if (*dropped)
            return context.ill_formed(at, "dcl.init.ref",
                                      "binding reference of type '{}' to "
                                      "value of type '{}' drops {}",
                                      t1, t2, dropped);
        return context.ill_formed(at, "dcl.init.ref",
                                  "binding reference of type '{}' to value "
                                  "of type '{}' not permitted due to "
                                  "incompatible qualifiers",
                                  t1, t2);
    }
    const char *kind = "non-const";
    if (cv1.volatile_)
        kind = "volatile";
    const char *bound = "temporary of type";
    if (lvalue)
        bound = "value of unrelated type";
    return context.ill_formed(at, "dcl.init.ref",
                              "{} lvalue reference to type '{}' cannot bind "
                              "to a {} '{}'",
                              kind, t1, bound, t2);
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
            initializer.type(), reference.referred(), initializer.where());
        !made)
        return made.failure();
    if (scalar_imaginary_part(initializer))
        return context.not_yet(initializer.where(), "ext:gnu_complex",
                               "a reference to __imag__ of a real value");
    Type t1 = reference.referred();
    Type t2 = initializer.type();
    CvQualifiers cv1 = t1.qualifiers();
    CvQualifiers cv2 = t2.qualifiers();
    /* [dcl.init.ref]/4: "'cv1 T1' is reference-related to 'cv2 T2' if T1
       is similar to T2, or T1 is a base class of T2"; "reference-compatible
       ... if a prvalue of type 'pointer to cv2 T2' can be converted to the
       type 'pointer to cv1 T1' via a standard conversion sequence" */
    bool related = similar_types(t1, t2);
    bool to_base = !related && derived_to_base(t2, t1);
    related = related || to_base;
    if (related && context.one_of_narrow_pointer(t1, t2))
        return context.not_yet(initializer.where(),
                               "ext:microsoft_calling_convention",
                               "a reference to what a __ptr32 pointer points "
                               "to");
    /* (a function that does not throw is one that may) */
    bool compatible = false;
    if (to_base)
        compatible = cv2.within(cv1);
    else
        compatible = reference_compatible(context, t1, t2);
    if (compatible && t2.as_function_type())
        constants.addressed(initializer);
    if (to_base && compatible)
        return bind_to_base(reference, initializer);
    /* [class.bit]/3: "A non-const reference shall not bind to a
       bit-field"; a const one is bound to a temporary (5.4.2) */
    if (designates_bit_field(initializer)) {
        if (reference.is_lvalue() && (!cv1.const_ || cv1.volatile_)) {
            /* (a conditional's operands may be two) */
            if (auto field = designated_bit_field(initializer))
                return context.ill_formed(initializer.where(), "class.bit",
                                          "non-const reference cannot bind "
                                          "to bit-field '{}'",
                                          field->name());
            return context.ill_formed(initializer.where(), "class.bit",
                                      "non-const reference cannot bind to "
                                      "bit-field");
        }
        return temporary_bound(t1, initializer, !reference.is_lvalue());
    }
    if (!initializer.is_prvalue() && designates_lane(initializer)) {
        if (reference.is_lvalue() && (!cv1.const_ || cv1.volatile_))
            return context.ill_formed(initializer.where(),
                                      "ext:gnu_vector_size",
                                      "non-const reference cannot bind to "
                                      "vector element");
        return temporary_bound(t1, initializer, !reference.is_lvalue());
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
    /* 5.1.2, 5.3.2: "has a class type (i.e., T2 is a class type), where T1 is
       not reference-related to T2, and can be converted to an lvalue" (or
       "to an rvalue or function lvalue") "of type "cv3 T3", where "cv1 T1"
       is reference-compatible with "cv3 T3"": bound to the result of the
       conversion */
    if (!related && t2.as_class()) {
        auto chosen = UserConversionRules(context, direct)
                          .to_reference(initializer, reference);
        if (!chosen)
            return chosen.failure();
        if (chosen->function)
            return conversion_called(reference.type(), initializer, *chosen);
    }
    /* 5.2: "Otherwise, if the reference is an lvalue reference to a type
       that is not const-qualified or is volatile-qualified, the program is
       ill-formed" */
    if (reference.is_lvalue() && (!cv1.const_ || cv1.volatile_))
        return unbound_reference(t1, initializer, related);
    /* 5.3.1: an initializer that "is an rvalue (but not a bit-field) or
       function lvalue and "cv1 T1" is reference-compatible with "cv2 T2""
       (of class type here: a scalar's temporary is not lowered yet); "If
       the converted initializer is a prvalue, its type T4 is adjusted to
       type "cv1 T4" ([conv.qual]) and the temporary materialization
       conversion ([conv.rval]) is applied.  In any case, the reference is
       bound to the resulting glvalue" */
    if (compatible && initializer.category() != ValueCategory::Lvalue) {
        if (initializer.is_prvalue())
            return new (context) Materialize{initializer, t1};
        return initializer;
    }
    /* 5.4.4: "if T1 is reference-related to T2 ... if the reference is
       an rvalue reference, the initializer expression shall not be an
       lvalue" */
    if (!reference.is_lvalue() && related &&
        initializer.category() == ValueCategory::Lvalue)
        return context.ill_formed(initializer.where(), "dcl.init.ref",
                                  "an rvalue reference bound to an lvalue");
    /* 5.4.3: "cv1 shall be the same cv-qualification as, or greater
       cv-qualification than, cv2" */
    if (related && cv1.space != cv2.space)
        return unbound_reference(t1, initializer, related);
    if (related &&
        ((cv2.const_ && !cv1.const_) || (cv2.volatile_ && !cv1.volatile_)))
        return drops_qualifiers(context, initializer.where(), "dcl.init.ref",
                                t1, t2);
    return temporary_bound(t1, initializer, !reference.is_lvalue());
}

/* [dcl.init.ref]/5.4.2: "the initializer expression is implicitly converted
   to a prvalue of type "cv1 T1".  The temporary materialization conversion
   is applied and the reference is bound to the result." (5.4.1 of a class:
   by a user-defined conversion) */
Analysed<Expression>
InitializationRules::temporary_bound(Type referred, Expression initializer,
                                     bool rvalue_reference)
{
    if ((referred.as_function_type() || referred.as_array()) &&
        entity.kind == InitializedEntity::Kind::Variable) {
        const char *category = "rvalue";
        if (initializer.category() == ValueCategory::Lvalue)
            category = "lvalue";
        return context.ill_formed(entity_place(initializer), "dcl.init.ref",
                                  "reference to type '{}' could not bind to "
                                  "an {} of type '{}'",
                                  referred, category, initializer.type());
    }
    Restore<bool> binds(of_reference, true);
    if (referred.as_function_type() || referred.as_array())
        return no_conversion(referred, initializer);
    /* 5.4.1: "The result of the call to the conversion function, as described
       for the non-reference copy-initialization, is then used to
       direct-initialize the reference.": an rvalue reference to no lvalue
       (/5.4.4), and to one no more cv-qualified (/5.4.3) */
    if (auto from = initializer.type().as_class();
        from && !(context.unqualified(referred) ==
                  context.unqualified(initializer.type()))) {
        UserConversionRules conversions(context, direct);
        conversions.by_converting_constructor = true;
        Type value = context.unqualified(referred);
        Analysed<UserConversion> chosen = UserConversion{};
        if (value.as_class())
            chosen = conversions.to_class(initializer, value);
        else
            chosen = conversions.to_value(initializer, value);
        if (!chosen)
            return chosen.failure();
        if (chosen->function && yields_lvalue(*chosen->function)) {
            Type yielded =
                chosen->function->return_type().as_reference()->referred();
            if (rvalue_reference || (context.unqualified(yielded) == value &&
                                     yielded.qualifiers().volatile_ &&
                                     !referred.qualifiers().volatile_))
                return no_conversion(referred, initializer);
        } else if (chosen->function && value.as_class() &&
                   Declaration(*chosen->function).name().is_conversion()) {
            /* (a prvalue `const T4`, /5.4.3: no T &&) */
            Type yielded = chosen->function->return_type();
            CvQualifiers to = referred.qualifiers();
            CvQualifiers from_cv = yielded.qualifiers();
            if (context.unqualified(yielded) == value &&
                ((from_cv.const_ && !to.const_) ||
                 (from_cv.volatile_ && !to.volatile_)))
                return no_conversion(referred, initializer);
        }
    }
    /* (no explicit constructor makes it, in a direct-initialization of the
       reference either) */
    Restore<bool> copied(direct, direct && (!referred.as_class() ||
                                            initializer.type().as_class()));
    Restore<bool> bound(reference_temporary, true);
    auto value = copy_initialize(referred.unqualified(), initializer);
    if (!value)
        return value.failure();
    return new (context) Materialize(*value, referred);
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
        return unbound_reference(reference.referred(), initializer, true);
    if (!reference.is_lvalue() && lvalue)
        return context.ill_formed(initializer.where(), "dcl.init.ref",
                                  "an rvalue reference bound to an lvalue");
    if (initializer.is_prvalue())
        initializer = new (context) Materialize(initializer);
    return new (context) BaseSubobject(initializer, base);
}

/* [dcl.init.ref]/5 by a reference sequence: bound directly, a class
   prvalue after the temporary materialization conversion (5.3.1), or to
   a temporary of the converted value (5.4.2); [dcl.init]
   /17.9 by a standard conversion sequence: the lvalue transformations,
   then the conversion classified */
Analysed<Expression>
InitializationRules::convert_argument(Type parameter, Expression argument,
                                      const ConversionSequence &sequence)
{
    if (OverloadedAddress::to_resolve(argument, parameter)) {
        auto chosen = OverloadedAddress(context).resolved(argument, parameter);
        if (!chosen)
            return chosen.failure();
        argument = *chosen;
    }
    /* [over.ics.user], [over.ics.list]: by the constructor, or the list */
    if (sequence.form == ConversionSequence::Form::User ||
        argument.kind() == ExpressionKind::BracedList)
        return copy_initialize(parameter, argument);
    /* (of a class: a pointer's conversion to a base makes a temporary,
       which the reference binds) */
    if (sequence.reference && argument.type().as_class() &&
        sequence.conversion.operation == ConversionKind::DerivedToBase)
        return bind_to_base(*parameter.as_reference(), argument);
    /* [over.best.ics]/6: a class parameter of a derived class's argument
       is copy-initialized from it ([dcl.init]/17.6.2: by the
       base's constructors) */
    if (sequence.conversion.operation == ConversionKind::DerivedToBase &&
        parameter.as_class())
        return copy_initialize(parameter, argument);
    if (sequence.reference) {
        if (sequence.temporary || argument.is_prvalue() ||
            designated_bit_field(argument) || designates_lane(argument))
            return bind_reference(*parameter.as_reference(), argument);
        return argument;
    }
    auto value = pointer_value(argument);
    if (!value)
        return value.failure();
    if (sequence.conversion.writable_string)
        string_made_writable(argument.where(), parameter);
    if (sequence.conversion.operation == ConversionKind::DerivedToBase)
        if (Checked checked = pointer_base_conversion(*value, parameter);
            !checked)
            return checked.failure();
    auto converted =
        ConversionRules(context).apply(*value, parameter, sequence.conversion);
    if (converted && parameter.is_arithmetic())
        warn_changed_value(parameter, argument, *converted);
    return converted;
}

bool InitializationRules::is_direct(SyntaxElement initializer)
{
    return initializer && !initializer.is_token() &&
           !EqualInitializer::accepts(initializer.kind());
}

Analysed<Expression> InitializationRules::initialize_deduced(Type deduced,
                                                             Expression value,
                                                             bool directly)
{
    if (auto c = deduced.as_class()) {
        /* (a call's result becomes the variable, which is destroyed here:
           nothing else says so where the call was made before its class was
           instantiated, as one of a local class's later member) */
        if (Checked made = TemplateRules(context).complete(deduced); !made)
            return made.failure();
        if (value.is_prvalue())
            if (Checked made = object_made(value.where(), *c, true); !made)
                return made.failure();
    }
    if (!directly || !deduced.as_class())
        return copy_initialize(deduced, value);
    ScratchFrame<Expression> values(context.scratch);
    values.append(value);
    return direct_initialize(deduced, value.where(), values);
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
    auto value =
        constants.evaluate(prvalue, ConstantExpressionRules::Report::Refusals);
    if (!value)
        return value.failure();
    return value->has_value();
}

Analysed<Optional<ConstantValue>>
InitializationRules::constant_value(Expression prvalue)
{
    return constants.evaluate(prvalue,
                              ConstantExpressionRules::Report::Refusals);
}

Analysed<Optional<ConstantValue>>
InitializationRules::promoted_value(Expression &value)
{
    if (!value.is_prvalue())
        value = new (context) LvalueToRvalue{value};
    value = ConversionRules(context).promote_enumeration(value);
    auto constant = constant_value(value);
    /* (a variable length array's bound has none) */
    if (constant && *constant)
        constants.constant_evaluated(value);
    return constant;
}

/* [expr.const]/10: "A converted constant expression of type T is an
   expression, implicitly converted to type T, where the converted
   expression is a constant expression and the implicit conversion sequence
   contains only ... integral conversions ([conv.integral]) other than
   narrowing conversions ([dcl.init.list])" (no floating-integral
   conversion among them) */
Analysed<Optional<ConstantValue>>
InitializationRules::converted_constant(Type destination, Expression value,
                                        const char *what)
{
    /* /10: "user-defined conversions", the standard conversion after one of
       the same kinds */
    if (value.type().as_class() && !destination.as_class()) {
        auto called = conversion_result(destination, value);
        if (!called)
            return called.failure();
        value = *called;
    }
    constants.constant_evaluated(value);
    /* (an array's too, whose elements' cv-qualifiers are its own) */
    Type from = context.unqualified(value.type());
    Type to = destination.unqualified();
    if (from.is_floating_point() && to.is_integral())
        return context.ill_formed(value.where(), "expr.const",
                                  "conversion from '{}' to '{}' is not "
                                  "allowed in a converted constant expression",
                                  from, to);
    /* (no conversion of [conv] gives an integer of an address) */
    if (to.is_integral() && to != Type::fundamental(FundamentalType::Bool) &&
        (from.as_function_type() || from.as_pointer() || from.as_array()))
        return context.ill_formed(value.where(), "expr.const",
                                  "value of type '{}' is not implicitly "
                                  "convertible to '{}'",
                                  from, to);
    /* (narrowing judged on the value before it is converted, so the
       conversion's own change-of-value warning is not given too).
       OPTIMIZATION: no conversion, nothing narrowed: evaluated once */
    const bool unscoped = from.is_unscoped_enumeration();
    if (from != to && context.has(LanguageFeature::ListInitialization) &&
        (from.is_integral() || unscoped) && to.is_integral()) {
        FundamentalType f = from.fundamental_type();
        if (unscoped)
            f = from.as_enumeration()->underlying_type();
        FundamentalType t = to.fundamental_type();
        auto own = copy_initialize(from, value);
        if (!own)
            return own.failure();
        auto before = constant_value(*own);
        if (!before)
            return before.failure();
        if (!*before)
            return Optional<ConstantValue>();
        OperationValue after = context.converted_value(**before, f, t);
        /* (clang: "non-type template argument evaluates to 256, which
           cannot be narrowed to type 'unsigned char'") */
        if (!context.same_number(**before, f, after.value, t))
            return context.ill_formed(
                value.where(), "expr.const",
                "{} evaluates to {}, which cannot be narrowed to type '{}'",
                what, context.shown_integer(**before, f), to);
    }
    auto converted = copy_initialize(destination, value);
    if (!converted)
        return converted.failure();
    return constant_value(*converted);
}

Checked InitializationRules::literal_type(Location at, Type type)
{
    /* (an incomplete class is the definition's to say) */
    if (type.is_dependent() || type.has_placeholder() ||
        type.as_deduced_class())
        return done;
    if (!type.element_type().as_class() || !type.element_type().is_complete())
        return done;
    if (is_literal(type))
        return done;
    return context.ill_formed(
        at, "dcl.constexpr",
        "constexpr variable cannot have non-literal type '{}'",
        context.qualified(type, {.const_ = true}));
}

/* (the message is clang's, and so are the notes of why) */
Checked InitializationRules::check_constexpr(Location at, Variable variable,
                                             Expression initializer)
{
    if (variable.type().is_dependent() || initializer.is_type_dependent() ||
        (context.may_depend() && initializer.is_value_dependent()))
        return done;
    constants.initializes(variable, initializer);
    if (!variable.is_constexpr())
        return done;
    if (Checked literal = literal_type(at, variable.type()); !literal)
        return literal;
    auto constant = constants.variable(variable, initializer);
    if (!constant)
        return constant.failure();
    if (*constant)
        return done;
    if (constants.not_destroyed()) {
        Failed failed = context.ill_formed(
            at, "expr.const",
            "constexpr variable '{}' must have constant destruction",
            variable.name());
        explain_not_constant(initializer, variable.type());
        return failed;
    }
    Failed failed =
        not_constant(constants.variable_size().value_or(at), variable);
    explain_not_constant(initializer, variable.type());
    return failed;
}

Failed InitializationRules::not_constant(Location at, Variable variable)
{
    return context.ill_formed(
        at, "dcl.constexpr",
        "constexpr variable '{}' must be initialized by a constant expression",
        variable.name());
}

Failed InitializationRules::not_constinit(Location at, Location specifier)
{
    Failed failed = context.ill_formed(
        at, "dcl.constinit", "variable does not have a constant initializer");
    context.note(specifier, "required by 'constinit' specifier here");
    return failed;
}

void InitializationRules::check_omitted_elements(Variable variable,
                                                 Location constinit_at)
{
    if (context.refused_omissions() == refused_omissions)
        return;
    if (variable.is_constexpr())
        (void)not_constant(variable.where(), variable);
    else if (variable.is_constinit())
        (void)not_constinit(variable.where(), constinit_at);
}

Checked InitializationRules::fold_static_member(Variable member,
                                                Expression value)
{
    /* (a constexpr one's was evaluated as it must be, check_constexpr) */
    if (member.scope().kind() != ScopeKind::Class ||
        member.scope().is_templated() || member.is_constexpr() ||
        !member.is_potentially_constant() || value.is_value_dependent())
        return done;
    auto constant = constants.variable(member, value);
    if (!constant)
        return constant.failure();
    if (*constant || member.is_inline() || member.is_initialized_outside() ||
        constants.refused_quietly())
        return done;
    /* [class.static.data]/4: "a brace-or-equal-initializer in which every
       initializer-clause that is an assignment-expression is a constant
       expression" */
    Failed failed = context.ill_formed(value.where(), "class.static.data",
                                       "in-class initializer for static data "
                                       "member is not a constant expression");
    explain_not_constant(value, member.type());
    return failed;
}

/* [dcl.constinit]/2: "If a variable declared with the constinit specifier
   has dynamic initialization, the program is ill-formed." */
Checked InitializationRules::check_constinit(Location at, Variable variable,
                                             Expression initializer,
                                             Optional<Location> reported)
{
    bool thread = variable.thread_storage() == ThreadStorage::Static;
    if ((!variable.is_constinit() && !thread) ||
        variable.type().is_dependent() || initializer.is_type_dependent() ||
        initializer.is_value_dependent())
        return done;
    auto constant = constants.variable(variable, initializer);
    if (!constant)
        return constant.failure();
    if (*constant)
        return done;
    /* [ext:gnu_thread_local] (clang's words) */
    if (!variable.is_constinit()) {
        Failed failed = context.ill_formed(
            initializer.where(), "ext:gnu_thread_local",
            "initializer for thread-local variable must be a constant "
            "expression");
        explain_not_constant(initializer, variable.type());
        return failed;
    }
    Failed failed = not_constinit(reported.value_or(initializer.where()), at);
    explain_not_constant(initializer, variable.type());
    return failed;
}

void InitializationRules::explain_not_constant(Expression prvalue,
                                               Type declared)
{
    constants.explain(prvalue, declared);
}

void InitializationRules::check_full_expression(Expression full)
{
    (void)warn_operations(full, false);
}

/* OPTIMIZATION: [expr.const]: nothing can know the value of a variable that is
   not const (nor a reference, which may name one that is), so no evaluation is
   begun for one, as most operands are.  (A std::nullptr_t is not read:
   [conv.lval]/3.1) */
static bool is_never_constant(Declaration named)
{
    auto variable = named.as_variable();
    if (!variable)
        return false;
    Type type = variable->type();
    return !type.is_const() && (type.is_integral() || type.as_pointer());
}

/* a post-order walk: each operation's operands' values once, so that the
   walk is linear in the expression (a variable's initializer is
   evaluate's, whose operations were checked with their own
   full-expression) */
Optional<ConstantValue> InitializationRules::warn_operations(Expression e,
                                                             bool wanted)
{
    /* OPTIMIZATION: down through what has no value here to the first
       operation, and no value found that nobody asks for: most
       full-expressions have no operation on constants */
    for (bool deeper = true; deeper;) {
        switch (e.kind()) {
        case ExpressionKind::Name:
            return none_value;
        case ExpressionKind::Literal:
            if (!wanted)
                return none_value;
            deeper = false;
            break;
        case ExpressionKind::LvalueToRvalue: {
            Expression operand = e.operand();
            if (operand.kind() != ExpressionKind::Name) {
                e = operand;
                wanted = false;
                break;
            }
            if (!wanted)
                return none_value;
            deeper = false;
            break;
        }
        case ExpressionKind::Member:
            e = e.object();
            wanted = false;
            break;
        case ExpressionKind::AddressOf:
        case ExpressionKind::Indirection:
        case ExpressionKind::Materialize:
            e = e.operand();
            wanted = false;
            break;
        default:
            deeper = false;
            break;
        }
    }
    /* (deeper than the stack allows: no warnings) */
    if (port::stack_guard_low())
        return none_value;
    /* (a vector is no one value) */
    if (e.type().as_vector() || e.type().as_complex()) {
        for (Expression operand : e.operands())
            (void)warn_operations(operand, false);
        return none_value;
    }
    switch (e.kind()) {
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::Property:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Constant:
    /* (its statements' expressions were each checked) */
    case ExpressionKind::StatementExpression:
    case ExpressionKind::LabelAddress:
    case ExpressionKind::BlockLiteral:
    case ExpressionKind::VariableBound:
    case ExpressionKind::VariableSize:
        return none_value;
    case ExpressionKind::Literal:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
        /* (known to the instantiation alone) */
        if (e.is_value_dependent())
            return none_value;
        return e.value();
    case ExpressionKind::LvalueToRvalue:
        if (e.operand().kind() == ExpressionKind::Name) {
            if (is_never_constant(e.operand().named()))
                return none_value;
            auto value =
                constants.evaluate(e, ConstantExpressionRules::Report::Nothing);
            if (!value)
                return none_value;
            return *value;
        }
        (void)warn_operations(e.operand(), false);
        return none_value;
    case ExpressionKind::Conversion: {
        auto operand = warn_operations(e.operand(), wanted);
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
        (void)warn_operations(e.callee(), false);
        for (Expression argument : e.arguments())
            (void)warn_operations(argument, false);
        return none_value;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
    case ExpressionKind::Aggregate:
    case ExpressionKind::BracedList:
    case ExpressionKind::VectorOperation:
        if (e.kind() == ExpressionKind::MemberCall)
            (void)warn_operations(e.object_pointer(), false);
        for (Expression argument : e.arguments())
            (void)warn_operations(argument, false);
        return none_value;
    case ExpressionKind::New:
    case ExpressionKind::Throw:
    case ExpressionKind::Await:
        for (Expression operand : e.operands())
            (void)warn_operations(operand, false);
        return none_value;
    case ExpressionKind::TypeId:
    case ExpressionKind::Caught:
        return none_value;
    case ExpressionKind::Delete:
    case ExpressionKind::Destroy:
    case ExpressionKind::DynamicCast:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Materialize:
    case ExpressionKind::Designated:
    case ExpressionKind::BitCast:
        (void)warn_operations(e.operand(), false);
        return none_value;
    case ExpressionKind::Member:
        (void)warn_operations(e.object(), false);
        return none_value;
    case ExpressionKind::Name:
    case ExpressionKind::MemberAddress:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::This:
    case ExpressionKind::Assigned:
        return none_value;
    case ExpressionKind::Assignment:
        (void)warn_operations(e.assigned_object(), false);
        (void)warn_operations(e.assigned_value(), false);
        return none_value;
    case ExpressionKind::PostIncrement:
        (void)warn_operations(e.operand(), false);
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
        ConstantValue known;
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
    /* (the implicit definitions' own) */
    case ExpressionKind::ArrayElement:
    case ExpressionKind::Elementwise:
    case ExpressionKind::Forwarded:
        return none_value;
    case ExpressionKind::Logical:
    case ExpressionKind::Comma:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::VectorElement:
        (void)warn_operations(e.left(), false);
        (void)warn_operations(e.right(), false);
        return none_value;
    case ExpressionKind::Conditional:
        (void)warn_operations(e.condition(), false);
        (void)warn_operations(e.if_true(), false);
        (void)warn_operations(e.if_false(), false);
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
        common::Int128 wrapped =
            context.integer_of(value.value, binary.type().representation());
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

/* [temp.inst]/3: whether an object of the pattern `of` has a default member
   initializer, which each instantiation has its own of (a lambda-expression
   of it is one closure type, whoever makes an object) */
bool InitializationRules::awaits_initializer(Class of)
{
    bool awaits = false;
    for (Declaration d : of.members())
        if (auto member = d.as_data_member())
            awaits = awaits || member->has_default_initializer();
    return awaits;
}

/* [class.mem]/10: a default member initializer may not need the implicit
   default constructor of its own class, which needs them all */
Checked InitializationRules::initializers_known(Location at, Type type)
{
    auto pending = context.enclosing_initializer_class();
    auto c = type.as_class();
    if (!pending || !c || !(*c == *pending) ||
        !c->default_constructor_is_implicit())
        return done;
    if (c->is_pattern())
        return context.not_yet(at, "class.mem",
                               "an object of a class initialized in a default "
                               "member initializer of its own");
    /* the one being analysed: of a specialization the one being
       instantiated, else the first still waiting */
    Optional<DataMember> needed;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member();
            member && !needed &&
            (member->initializer_instantiation() == Instantiation::Defining ||
             (member->initializer_instantiation() == Instantiation::Used &&
              !member->default_initializer())))
            needed = *member;
    if (!needed)
        return done;
    /* (clang's words) */
    if (needed->initializer_instantiation() == Instantiation::Defining)
        return context.ill_formed(c->where(), "class.mem",
                                  "default member initializer for '{}' uses "
                                  "itself",
                                  needed->name());
    Failed failed = context.ill_formed(
        c->where(), "class.mem",
        "default member initializer for '{}' needed within definition of "
        "enclosing class '{}' outside of member functions",
        needed->name(), Declaration(*c).name());
    context.note(at,
                 "in evaluation of exception specification for '{}' "
                 "needed here",
                 Declaration(*c).name());
    return failed;
}

} // namespace cplusplus::sema

} // extern "C++"
