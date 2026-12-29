/*
 * pointer-casts.cpp: the casts ([expr.cast]/4's list, [expr.static.cast],
 * [expr.const.cast], [expr.reinterpret.cast]) that convert a pointer or
 * give a glvalue another type: the old analysis's pointer_conversion,
 * class_pointer_cast and reference_cast
 * (sema/expression/cast-expression.cpp).
 *
 * [expr.cast]/4: "If a conversion can be interpreted in more than one of
 * the ways listed above, the interpretation that appears first in the list
 * is used": the branches are in that order, each asked for by the casts
 * `kinds` may perform.
 */
#include "expressions.h"
#include "../../context/expression-nodes.h"
#include "../class/access.h"
#include "../conversion/standard-conversions.h"
#include "../conversion/composite-types.h"
#include "../initialization/initialization.h"
#include "../overload/implicit-conversion-sequence.h"
#include "../overload/user-conversion.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

bool cast_by_static(WrittenCast kinds)
{
    return kinds != WrittenCast::Reinterpret && kinds != WrittenCast::Const;
}

bool cast_by_const(WrittenCast kinds)
{
    return kinds != WrittenCast::Reinterpret && kinds != WrittenCast::Static;
}

bool cast_by_reinterpret(WrittenCast kinds)
{
    return kinds != WrittenCast::Static && kinds != WrittenCast::Const;
}

const char *cast_spelling(WrittenCast kinds)
{
    switch (kinds) {
    case WrittenCast::Static:
        return "static_cast";
    case WrittenCast::Reinterpret:
        return "reinterpret_cast";
    case WrittenCast::Const:
        return "const_cast";
    case WrittenCast::Dynamic:
        return "dynamic_cast";
    case WrittenCast::Functional:
    case WrittenCast::Braced:
        return "functional-style cast";
    case WrittenCast::Notation:
    case WrittenCast::Implicit:
    case WrittenCast::ConvertVector:
        break;
    }
    return "C-style cast";
}

/* `to` has every const and volatile of `from` */
static bool keeps(CvQualifiers from, CvQualifiers to)
{
    to.space = from.space;
    return from.within(to);
}

/* what a type is a pointer, a pointer to member or an array of (none:
   another type) */
static Optional<Type> next_level(Type type)
{
    if (auto pointer = type.as_pointer())
        return pointer->pointee();
    if (auto member = type.as_member_pointer())
        return member->member_type();
    if (auto array = type.as_array())
        return array->element();
    return none_value;
}

/* [expr.const.cast]/7: whether a cast from the pointer type `from` to the
   pointer type `to`, of types that need not be similar, casts away
   constness: a level where the source has a cv-qualifier the target lacks,
   or where they differ below one without const ([conv.qual]/3); the levels
   one type has more of are not compared ([impl.clang]; an array's level is
   one with its elements', each qualifier of the target down to there
   counted) */
bool casts_away_constness(Type from, Type to)
{
    bool const_above = true;
    for (;;) {
        auto a = next_level(from);
        auto b = next_level(to);
        if (!a || !b)
            return false;
        from = *a;
        to = *b;
        CvQualifiers cvb = to.qualifiers();
        while (from.as_array()) {
            auto inner = next_level(to);
            if (!inner)
                break;
            from = from.as_array()->element();
            to = *inner;
            cvb.const_ = cvb.const_ || to.qualifiers().const_;
            cvb.volatile_ = cvb.volatile_ || to.qualifiers().volatile_;
        }
        CvQualifiers cva = from.qualifiers();
        if (!keeps(cva, cvb))
            return true;
        if (!keeps(cvb, cva) && !const_above)
            return true;
        const_above = const_above && cvb.const_;
    }
}

Failed ExpressionRules::casts_away(Location at, WrittenCast kinds, Type from,
                                   Type to)
{
    const char *subclause = "expr.static.cast";
    if (kinds == WrittenCast::Reinterpret)
        subclause = "expr.reinterpret.cast";
    return context.ill_formed(at, subclause,
                              "{} from '{}' to '{}' casts away qualifiers",
                              cast_spelling(kinds), from, to);
}

/* [expr.static.cast]/2, /11: "If B is a virtual base class of D or a base
   class of a virtual base class of D ... the program is ill-formed."; and
   one unambiguous base class, accessible unless the cast notation asks
   ([expr.cast]/4: "the conversion is valid even if the base class is
   inaccessible") */
Checked ExpressionRules::downcast(Location at, WrittenCast kinds, Class base,
                                  Class derived)
{
    Class::BaseSubobjects found = derived.find_base(base);
    if (found.count > 1) {
        Failed failed =
            context.ill_formed(at, "expr.static.cast",
                               "ambiguous cast from base '{}' to derived '{}'",
                               Declaration(base), Declaration(derived));
        return failed;
    }
    if (found.virtual_base)
        return context.ill_formed(
            at, "expr.static.cast",
            "cannot cast '{}' to '{}' via virtual base '{}'", Declaration(base),
            Declaration(derived),
            context.declaration(*found.virtual_base).name());
    if (kinds == WrittenCast::Static)
        return AccessRules(context).base_accessible(at, derived, base, true);
    return done;
}

/* ... and to a base class ([conv.ptr]/3) */
Checked ExpressionRules::upcast(Location at, WrittenCast kinds, Class derived,
                                Class base)
{
    if (Checked checked = InitializationRules(context).base_conversion(
            at, derived, base, false);
        !checked)
        return checked;
    if (kinds == WrittenCast::Static)
        return AccessRules(context).base_accessible(at, derived, base);
    return done;
}

/* [expr.cast]/5: "If both the operand and destination types are class types
   and one or both are incomplete, it is unspecified whether the static_cast
   or the reinterpret_cast interpretation is used": both completed where
   they can be ([temp.inst]/2), an incomplete one is unrelated
   ([impl.clang]) */
Analysed<ExpressionRules::ClassRelation>
ExpressionRules::class_relation(Location at, Type from, Type to)
{
    auto a = from.as_class();
    auto b = to.as_class();
    if (!a || !b || Declaration(*a) == Declaration(*b))
        return ClassRelation::None;
    TemplateRules templates(context);
    if (Checked made = templates.complete(from.unqualified()); !made)
        return made.failure();
    if (Checked made = templates.complete(to.unqualified()); !made)
        return made.failure();
    if (a->derives_from(*b))
        return ClassRelation::ToBase;
    if (b->derives_from(*a))
        return ClassRelation::ToDerived;
    /* [temp.inst]/3: a default member initializer is not instantiated
       with its class, but here it is: the bases are not known yet */
    if (b->specialization() && !to.is_complete() &&
        (b->instantiation() == Instantiation::Defining ||
         context.in_definition_of(*b)))
        return context.not_yet(at, "temp.inst",
                               "a cast to a class being instantiated");
    return ClassRelation::None;
}

/* `value`, a prvalue of a pointer type, cast to the pointer type `to` */
Analysed<Expression> ExpressionRules::pointer_cast(Location at, Type to,
                                                   Expression value,
                                                   WrittenCast kinds)
{
    Type from = value.type().unqualified();
    Type result = to.unqualified();
    Type pointee = from.as_pointer()->pointee();
    Type target = result.as_pointer()->pointee();
    bool by_static = cast_by_static(kinds);
    bool by_const = cast_by_const(kinds);
    bool kept = keeps(pointee.qualifiers(), target.qualifiers());
    bool alike = similar_types(from, result);
    /* [ext:clang_address_space]: to another one only a C-style cast */
    if (kinds != WrittenCast::Notation && kinds != WrittenCast::Functional &&
        pointee.qualifiers().space != target.qualifiers().space)
        return no_cast(at, kinds, value, to);
    /* [expr.static.cast]/4: the implicit conversions (of similar types
       through an array, by const_cast's rule below) */
    if (by_static && !(pointee.as_array() && target.as_array())) {
        auto classified =
            ConversionRules(context).classify_pointer(value, from, result);
        if (!classified)
            return classified.failure();
        if (*classified &&
            (*classified)->operation != ConversionKind::DerivedToBase)
            return new (context) ConversionExpression(
                at, value, result, (*classified)->operation, kinds);
    }
    /* [expr.const.cast]/3: "For two similar types T1 and T2, a prvalue of
       type T1 may be explicitly converted to the type T2 using a
       const_cast if, considering the cv-decompositions of both types, each
       P1_i is the same as P2_i for all i"; /9: not of functions */
    /* ([impl.clang]: through an array of unknown bound by the other casts
       alone, P0388) */
    if (alike && kinds == WrittenCast::Const && !same_bounds(from, result))
        return no_cast(at, kinds, value, to);
    if (alike && by_const && !target.as_function_type())
        return new (context) ConversionExpression(
            at, value, result, ConversionKind::Qualification, kinds);
    if (alike && !casts_away_constness(from, result))
        return new (context) ConversionExpression(
            at, value, result, ConversionKind::Qualification, kinds);
    if (kinds == WrittenCast::Const)
        return no_cast(at, kinds, value, to);
    /* [conv.ptr]/3, [expr.static.cast]/11 */
    if (by_static) {
        auto relation = class_relation(at, pointee, target);
        if (!relation)
            return relation.failure();
        if (*relation != ClassRelation::None && !kept && !by_const)
            return casts_away(at, kinds, value.type(), to);
        if (*relation == ClassRelation::ToBase) {
            if (Checked checked =
                    upcast(at, kinds, *pointee.as_class(), *target.as_class());
                !checked)
                return checked.failure();
            return new (context) ConversionExpression(
                at, value, result, ConversionKind::DerivedToBase, kinds);
        }
        if (*relation == ClassRelation::ToDerived) {
            if (Checked checked = downcast(at, kinds, *pointee.as_class(),
                                           *target.as_class());
                !checked)
                return checked.failure();
            return new (context) ConversionExpression(
                at, value, result, ConversionKind::BaseToDerived, kinds);
        }
    }
    /* [conv.ptr]/2 "followed by a const_cast"; [expr.static.cast]/13: "A
       prvalue of type "pointer to cv1 void" can be converted to a prvalue
       of type "pointer to cv2 T", where T is an object type and cv2 is the
       same cv-qualification as, or greater cv-qualification than, cv1" */
    bool from_void = pointee.is_void() && !target.as_function_type();
    if (by_static && !by_const && from_void) {
        if (!kept)
            return casts_away(at, kinds, value.type(), to);
        return new (context) ConversionExpression(
            at, value, result, ConversionKind::PointerFromVoid, kinds);
    }
    if (kinds == WrittenCast::Static) {
        if (pointee.as_class() && target.as_class())
            return context.ill_formed(
                at, "expr.static.cast",
                "static_cast from '{}' to '{}', which are not related by "
                "inheritance, is not allowed",
                value.type(), to);
        return no_cast(at, kinds, value, to);
    }
    /* [expr.reinterpret.cast]/6, /7, /8 (a function pointer to an object
       pointer "or vice versa is conditionally-supported"): the same
       address; /2: "The reinterpret_cast operator shall not cast away
       constness" */
    if (!by_const && casts_away_constness(from, result))
        return casts_away(at, kinds, value.type(), to);
    ConversionKind conversion = ConversionKind::Pointer;
    if (by_static && from_void)
        conversion = ConversionKind::PointerFromVoid;
    if (by_static && target.is_void() && !pointee.as_function_type())
        conversion = ConversionKind::PointerToVoid;
    return new (context)
        ConversionExpression(at, value, result, conversion, kinds);
}

Failed ExpressionRules::loses_information(Location at, Type to)
{
    return context.ill_formed(at, "expr.reinterpret.cast",
                              "cast from pointer to smaller type '{}' "
                              "loses information",
                              to);
}

/* [expr.reinterpret.cast]/4: "A pointer can be explicitly converted to any
   integral type large enough to hold all values of its type"; /5: "A value
   of integral type or enumeration type can be explicitly converted to a
   pointer": the address's bits (the mapping is the implementation's) */
Analysed<Expression> ExpressionRules::pointer_integer_cast(Location at, Type to,
                                                           Expression value,
                                                           WrittenCast kinds)
{
    Type result = to.unqualified();
    if (!cast_by_reinterpret(kinds))
        return no_cast(at, kinds, value, to);
    if (result.as_pointer())
        return new (context) ConversionExpression(
            at, value, result, ConversionKind::IntegralToPointer, kinds);
    const bool loses =
        context.layout(result)->size < context.layout(value.type())->size;
    /* ([impl.clang]: a warning with -fms-extensions) */
    if (result.representation() == FundamentalType::Bool ||
        (loses && !context.microsoft_extensions()))
        return loses_information(at, to);
    if (loses)
        context.warning(at, "pointer-to-int-cast",
                        "cast to smaller integer type '{}' from '{}'", to,
                        value.type());
    return new (context) ConversionExpression(
        at, value, result, ConversionKind::PointerToIntegral, kinds);
}

/* what a cast of the glvalue `operand` to the reference type `to` that
   keeps its address makes: the object (its base class subobject, the object
   it is the base class subobject of) as a glvalue of the type referred to:
   [expr.cast]/1 "an lvalue if T is an lvalue reference type or an rvalue
   reference to function type and an xvalue if T is an rvalue reference to
   object type" */
Expression ExpressionRules::glvalue_cast(Location at, ReferenceType to,
                                         Expression operand,
                                         ConversionKind conversion,
                                         WrittenCast kinds)
{
    ValueCategory category = ValueCategory::Xvalue;
    if (to.is_lvalue() || to.referred().as_function_type())
        category = ValueCategory::Lvalue;
    return new (context)
        GlvalueCast(at, operand, to.referred(), category, conversion, kinds);
}

/* the class `c` could be initialized from another type's value: by a
   constructor (which one is overload resolution's) */
/*
 * [expr.static.cast]/2, /3, /4, [expr.const.cast]/4,
 * [expr.reinterpret.cast]/11: `operand` cast to the reference type `to`
 */
Analysed<Expression> ExpressionRules::reference_cast(Location at,
                                                     ReferenceType to,
                                                     Expression operand,
                                                     WrittenCast kinds)
{
    Type referred = to.referred();
    Type from = operand.type();
    Expression given = operand;
    bool by_static = cast_by_static(kinds);
    bool by_const = cast_by_const(kinds);
    bool by_reinterpret = cast_by_reinterpret(kinds);
    bool kept = keeps(from.qualifiers(), referred.qualifiers());
    bool array = from.as_array() || referred.as_array();
    bool same = !array && from.unqualified() == referred.unqualified();
    /* [dcl.init.ref]/5.3, /5.4: a reference that binds a temporary */
    bool binds_rvalue = !to.is_lvalue() || (referred.qualifiers().const_ &&
                                            !referred.qualifiers().volatile_);
    /* [conv.rval]: a class prvalue's temporary ([expr.const.cast]/3: "if T1
       is a class type, a prvalue of type T1 can be converted to an xvalue
       of type T2 using the cast const_cast<T2&&>") */
    if (operand.is_prvalue() && from.as_class() && binds_rvalue &&
        (by_static || (kinds == WrittenCast::Const && !to.is_lvalue()))) {
        /* (const where the cast's type is: [expr.const]/4) */
        Type made = from;
        if (same)
            made = referred;
        operand = new (context) Materialize(operand, made);
        from = made;
    }
    /* a function: itself, or the lvalue *reinterpret_cast<T2 *>(p) of
       [expr.reinterpret.cast]/11 */
    if (referred.as_function_type() || from.as_function_type()) {
        /* [expr.static.cast]/4, [dcl.init.ref]/4: a function that does not
           throw is reference-compatible with one that may */
        if (same || (by_static && from.as_function_type() &&
                     reference_compatible(context, referred, from)))
            return glvalue_cast(at, to, operand, ConversionKind::Identity,
                                kinds);
        /* (a pointer to it, [conv.func]) */
        if (by_static && binds_rvalue && !referred.as_function_type() &&
            direct_binds(at, to, operand))
            return converted_temporary(at, to, operand, kinds);
        if (!by_reinterpret || operand.is_prvalue())
            return no_reference_cast(at, kinds, operand, to);
        return glvalue_cast(at, to, operand, ConversionKind::Pointer, kinds);
    }
    if (by_static && !same && has_conversions(given)) {
        auto relation = class_relation(at, from, referred);
        if (!relation)
            return relation.failure();
        if (*relation == ClassRelation::None) {
            auto converted = reference_conversion(at, to, given, kinds);
            if (!converted)
                return converted.failure();
            if (*converted)
                return **converted;
        }
    }
    bool rvalue = operand.category() != ValueCategory::Lvalue;
    /* (a scalar's or an array's temporary: the initialization's) */
    if (operand.is_prvalue()) {
        if (!by_static || !binds_rvalue)
            return no_reference_cast(at, kinds, operand, to);
        return bound_temporary(at, to, operand);
    }
    if (designates_lane(operand))
        return context.not_yet(at, "ext:gnu_vector_size",
                               "a cast of a vector's lane to a reference");
    if (designates_bit_field(operand)) {
        if (same && to.is_lvalue() && !referred.qualifiers().const_) {
            /* (of a conditional's two fields there is no one to name) */
            if (auto field = designated_bit_field(operand))
                return context.ill_formed(
                    at, "class.bit",
                    "non-const reference cannot bind to bit-field '{}'",
                    field->name());
            return context.ill_formed(at, "class.bit",
                                      "non-const reference cannot bind to "
                                      "bit-field");
        }
        /* [expr.static.cast]/3: "otherwise, the lvalue-to-rvalue conversion
           ([conv.lval]) is applied to the bit-field and the resulting
           prvalue is used as the expression of the static_cast for the
           remainder of this subclause" */
        if (!by_static || (to.is_lvalue() && !referred.qualifiers().const_))
            return no_reference_cast(at, kinds, operand, to);
        return bound_temporary(at, to, new (context) LvalueToRvalue{operand});
    }
    bool alike = same || similar_types(from, referred);
    if (alike) {
        /* [impl.clang]: an xvalue to a non-const lvalue reference is the
           reinterpret_cast's alone */
        if (rvalue && to.is_lvalue() && !(by_static && binds_rvalue) &&
            kinds != WrittenCast::Reinterpret &&
            kinds != WrittenCast::Notation && kinds != WrittenCast::Functional)
            return no_reference_cast(at, kinds, operand, to);
        bool away = !kept;
        if (!same)
            away = casts_away_constness(pointer_type(from),
                                        pointer_type(referred));
        if (away && !by_const) {
            if (kinds == WrittenCast::Reinterpret)
                return casts_away(at, kinds, from, to.type());
            if (to.is_lvalue())
                return drops_qualifiers(context, at, "expr.static.cast",
                                        referred, from);
            return context.ill_formed(
                at, "expr.static.cast",
                "cannot cast from lvalue of type '{}' to rvalue reference "
                "type '{}'; types are not compatible",
                from, to.type());
        }
        return glvalue_cast(at, to, operand, ConversionKind::Identity, kinds);
    }
    if (kinds == WrittenCast::Const)
        return no_reference_cast(at, kinds, operand, to);
    if (by_static) {
        auto relation = class_relation(at, from, referred);
        if (!relation)
            return relation.failure();
        if (*relation != ClassRelation::None) {
            if (rvalue && !binds_rvalue)
                return no_reference_cast(at, kinds, operand, to);
            if (!kept && !by_const)
                return casts_away(at, kinds, from, to.type());
        }
        if (*relation == ClassRelation::ToBase) {
            if (Checked checked =
                    upcast(at, kinds, *from.as_class(), *referred.as_class());
                !checked)
                return checked.failure();
            return glvalue_cast(at, to, operand, ConversionKind::DerivedToBase,
                                kinds);
        }
        if (*relation == ClassRelation::ToDerived) {
            if (Checked checked =
                    downcast(at, kinds, *from.as_class(), *referred.as_class());
                !checked)
                return checked.failure();
            return glvalue_cast(at, to, operand, ConversionKind::BaseToDerived,
                                kinds);
        }
        /* (there is no temporary of an incomplete class) */
        if (binds_rvalue && !referred.as_array() &&
            !(referred.as_class() && !referred.is_complete()) &&
            direct_binds(at, to, operand))
            return converted_temporary(at, to, operand, kinds);
        if (kinds == WrittenCast::Static)
            return no_reference_cast(at, kinds, operand, to);
    }
    /* [expr.reinterpret.cast]/11: "A glvalue of type T1, designating an
       object x, can be cast to the type "reference to T2" if an expression
       of type "pointer to T1" can be explicitly converted to the type
       "pointer to T2" using a reinterpret_cast.  The result is that of
       *reinterpret_cast<T2 *>(p) where p is a pointer to x of type "pointer
       to T1"" */
    if (!by_const &&
        casts_away_constness(pointer_type(from), pointer_type(referred)))
        return casts_away(at, kinds, from, to.type());
    return glvalue_cast(at, to, operand, ConversionKind::Pointer, kinds);
}

/* [expr.static.cast]/4: "T t(E);" of a reference `to` that binds `operand`
   directly initialized: a temporary of the converted value, a class's
   explicit conversion function's too.  /1: "If T is an lvalue reference type
   or an rvalue reference to function type, the result is an lvalue": the
   temporary's glvalue as one */
Analysed<Expression> ExpressionRules::converted_temporary(Location at,
                                                          ReferenceType to,
                                                          Expression operand,
                                                          WrittenCast kinds)
{
    auto bound = direct_bound(at, to, operand);
    if (!bound || !to.is_lvalue() || bound->category() == ValueCategory::Lvalue)
        return bound;
    return glvalue_cast(at, to, *bound, ConversionKind::Identity, kinds);
}

/* [expr.static.cast]/4: `operand`, of a class, by a conversion function to
   the reference type `to`, or to a value its temporary holds
   ([over.match.ref], [dcl.init.ref]/5.4.1); none: only another cast of
   `kinds` is left */
Analysed<Optional<Expression>>
ExpressionRules::reference_conversion(Location at, ReferenceType to,
                                      Expression operand, WrittenCast kinds)
{
    auto chosen = UserConversionRules(context, true).to_reference(operand, to);
    if (!chosen)
        return chosen.failure();
    CvQualifiers cv = to.referred().qualifiers();
    if (!chosen->function && !chosen->ambiguous) {
        if (to.is_lvalue() && (!cv.const_ || cv.volatile_))
            return Optional<Expression>();
        /* ([expr.cast]/4: a temporary, else a reinterpret_cast) */
        if (kinds != WrittenCast::Static)
            return Optional<Expression>();
    }
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary, .place = at});
    initialization.direct = true;
    auto bound = initialization.bind_reference(to, operand);
    if (!bound)
        return bound.failure();
    return Optional<Expression>(*bound);
}

Type ExpressionRules::pointer_type(Type pointee)
{
    return context.pointer_to(pointee);
}

Analysed<Expression>
ExpressionRules::direct_bound(Location at, ReferenceType to, Expression operand)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Temporary, .place = at});
    initialization.direct = true;
    return initialization.bind_reference(to, operand);
}

bool ExpressionRules::direct_binds(Location at, ReferenceType to,
                                   Expression operand)
{
    Diagnostics::Trap trap(context);
    return static_cast<bool>(direct_bound(at, to, operand)) && !trap.sprung();
}

Analysed<Expression> ExpressionRules::bound_temporary(Location at,
                                                      ReferenceType to,
                                                      Expression operand)
{
    return InitializationRules(
               context,
               {.kind = InitializedEntity::Kind::Temporary, .place = at})
        .bind_reference(to, operand);
}

/* no cast of `kinds` converts `operand` to the reference type `to`, in
   clang's words */
Failed ExpressionRules::no_reference_cast(Location at, WrittenCast kinds,
                                          Expression operand, ReferenceType to)
{
    bool rvalue = operand.category() != ValueCategory::Lvalue;
    if (kinds == WrittenCast::Static && to.is_lvalue()) {
        if (rvalue)
            return context.ill_formed(
                at, "expr.static.cast",
                "non-const lvalue reference to type '{}' cannot bind to a "
                "temporary of type '{}'",
                to.referred(), operand.type());
        return context.ill_formed(
            at, "expr.static.cast",
            "non-const lvalue reference to type '{}' cannot bind to a value "
            "of unrelated type '{}'",
            to.referred(), operand.type());
    }
    if (rvalue && kinds != WrittenCast::Static)
        return context.ill_formed(at, "expr.cast",
                                  "{} from rvalue to reference type '{}'",
                                  cast_spelling(kinds), to.type());
    return no_cast(at, kinds, operand, to.type());
}

} // namespace cplusplus::sema2
