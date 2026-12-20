/*
 * initialization.cpp: [dcl.init] Initializers.
 */
#include "initialization.h"
#include "../expression/expressions.h"

namespace cplusplus::sema2
{

/* [dcl.init]/16: "The form of initialization (using parentheses or =) is
   generally insignificant, but does matter when the initializer or the
   entity being initialized has a class type" */
Analysed<Expression> InitializationRules::initialize(Type destination,
                                                     SyntaxElement written)
{
    SyntaxElement clause = syntax::equal_initializer_clause(written);
    if (!clause)
        return context.not_yet(written, "dcl.init",
                               "an initializer other than = expression");
    /* [dcl.init]/15: the = form is copy-initialization */
    ExpressionRules expressions(context);
    auto value = expressions.expression(clause);
    if (!value)
        return value.failure();
    return copy_initialize(destination, *value);
}

/* [dcl.init]/17: "The semantics of initializers are as follows.  The
   destination type is the type of the object or reference being
   initialized and the source type is the type of the initializer
   expression." */
Analysed<Expression>
InitializationRules::copy_initialize(Type destination, Expression initializer)
{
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
    if (source.as_array())
        return context.not_yet(initializer.where(), "conv.array",
                               "an array-to-pointer conversion");
    /* (the initializer's own cv-qualifiers go with [conv.lval]/1 below:
       the prvalue's type is "the cv-unqualified version of T") */
    if (!(source.unqualified() == destination.unqualified()))
        return context.not_yet(initializer.where(), "conv",
                               "a standard conversion");
    if (initializer.is_prvalue())
        return initializer; /* [over.ics.scs]: the identity conversion */
    /* [conv.lval]/1: "A glvalue of a non-function, non-array type T can be
       converted to a prvalue"; a class type's is a copy ([class.copy.ctor]) */
    if (initializer.type().as_class())
        return context.not_yet(initializer.where(), "class.copy.ctor",
                               "copying an object of class type");
    return context.lvalue_to_rvalue(initializer);
}

/* [dcl.init.ref]/5: "A reference to type 'cv1 T1' is initialized by an
   expression of type 'cv2 T2' as follows" (no class types, whose
   derived-to-base and conversion functions it also covers, and no
   function types yet) */
Analysed<Expression>
InitializationRules::bind_reference(ReferenceType reference,
                                    Expression initializer)
{
    Type t1 = reference.referred();
    Type t2 = initializer.type();
    if (t1.as_array() || t2.as_array())
        return context.not_yet(initializer.where(), "dcl.init.ref",
                               "binding a reference to an array");
    CvQualifiers cv1 = t1.qualifiers();
    CvQualifiers cv2 = t2.qualifiers();
    /* [dcl.init.ref]/4: "'cv1 T1' is reference-related to 'cv2 T2' if T1
       is similar to T2, or T1 is a base class of T2"; "reference-compatible
       ... if a prvalue of type 'pointer to cv2 T2' can be converted to the
       type 'pointer to cv1 T1' via a standard conversion sequence"
       (similar types of the model: the same type but for cv; a class's
       bases are not analysed yet) */
    bool related = t1.unqualified() == t2.unqualified();
    bool compatible = related && (!cv2.const_ || cv1.const_) &&
                      (!cv2.volatile_ || cv1.volatile_);
    if (t1.as_class() && !related)
        return context.not_yet(initializer.where(), "dcl.init.ref",
                               "binding a reference to another class type");
    /* 5.1: an lvalue reference and an lvalue initializer, T1
       reference-compatible with T2: "the reference is bound to the
       initializer expression lvalue" */
    if (reference.is_lvalue() && !initializer.is_prvalue() &&
        initializer.category() == ValueCategory::Lvalue && compatible)
        return initializer;
    /* 5.2: "Otherwise, if the reference is an lvalue reference to a type
       that is not const-qualified or is volatile-qualified, the program is
       ill-formed" */
    if (reference.is_lvalue() && (!cv1.const_ || cv1.volatile_))
        return context.ill_formed(initializer.where(), "dcl.init.ref",
                                  "an lvalue reference to a type not const, "
                                  "or volatile, bound to a temporary or to "
                                  "a less qualified type");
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

/* [expr.const]/11: "A constant expression is either a glvalue core
   constant expression that refers to an entity that is a permitted result
   of a constant expression ..., or a prvalue core constant expression";
   /5.8: an lvalue-to-rvalue conversion is one only of an object "usable in
   constant expressions" (/4: a constexpr variable).  Of the model's
   prvalues: a literal, and the value of a constexpr variable */
Analysed<bool> InitializationRules::is_constant(Expression prvalue)
{
    auto value = constant_value(prvalue);
    if (!value)
        return value.failure();
    return value->has_value();
}

Analysed<Optional<uint64_t>>
InitializationRules::constant_value(Expression prvalue)
{
    switch (prvalue.kind()) {
    case ExpressionKind::Literal:
        return Optional<uint64_t>(prvalue.value());
    case ExpressionKind::LvalueToRvalue: {
        /* a call's glvalue (of a function returning a reference): the
           call's own rule, /5.2 */
        if (prvalue.operand().kind() == ExpressionKind::Call)
            return constant_value(prvalue.operand());
        auto variable = prvalue.operand().named().as_variable();
        if (!variable || !variable->is_constexpr())
            return Optional<uint64_t>();
        /* (none in its own initializer, `constexpr int b = b;`: /5.8 asks
           an object "initialized with a constant expression") */
        auto initializer = variable->initializer();
        if (!initializer)
            return Optional<uint64_t>();
        return constant_value(*initializer);
    }
    /* /5.2: "an invocation of a non-constexpr function" is not a core
       constant expression; of a constexpr function, its evaluation
       decides */
    case ExpressionKind::Call:
        if (prvalue.called().constexpr_kind() == ConstexprKind::None)
            return Optional<uint64_t>();
        return context.not_yet(prvalue.where(), "expr.const",
                               "the constant evaluation of a call");
    case ExpressionKind::Name:
        return Optional<uint64_t>();
    }
    return Optional<uint64_t>();
}

} // namespace cplusplus::sema2
