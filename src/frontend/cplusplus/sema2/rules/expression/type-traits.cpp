/*
 * type-traits.cpp: [ext:clang_type_traits] (clang Language Extensions,
 * Type Trait Primitives): the compiler's answers to <type_traits>'
 * questions, a constant of type bool (std::size_t for __array_rank).  The
 * old analysis's ext/clang/type-traits.cpp and class-traits.cpp, for the
 * types sema2's model has: the traits of a type's category, __is_same,
 * and the properties of [class.prop] and [basic.types] of a scalar, an
 * array and a class.  A class of the model has only implicitly-declared
 * special members, no virtual function, base class, default member
 * initializer, or cv-qualified or reference member: it is trivial, and
 * its other properties are its members' and their accesses.
 *
 *     clang-type-trait-expression:
 *         clang-type-trait ( clang-type-trait-argument-list )
 */
#include "expressions.h"
#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

/* the keywords: clang's spellings of each trait (the first, the one its
   printer gives) */
struct TraitSpelling {
    const char *name;
    TypeTraitKind trait;
};
static constexpr std::array trait_names = {
    TraitSpelling{.name = "__is_void", .trait = TypeTraitKind::IsVoid},
    TraitSpelling{.name = "__is_integral", .trait = TypeTraitKind::IsIntegral},
    TraitSpelling{.name = "__is_floating_point",
                  .trait = TypeTraitKind::IsFloatingPoint},
    TraitSpelling{.name = "__is_arithmetic",
                  .trait = TypeTraitKind::IsArithmetic},
    TraitSpelling{.name = "__is_array", .trait = TypeTraitKind::IsArray},
    TraitSpelling{.name = "__is_bounded_array",
                  .trait = TypeTraitKind::IsBoundedArray},
    TraitSpelling{.name = "__is_unbounded_array",
                  .trait = TypeTraitKind::IsUnboundedArray},
    TraitSpelling{.name = "__is_pointer", .trait = TypeTraitKind::IsPointer},
    TraitSpelling{.name = "__is_lvalue_reference",
                  .trait = TypeTraitKind::IsLvalueReference},
    TraitSpelling{.name = "__is_rvalue_reference",
                  .trait = TypeTraitKind::IsRvalueReference},
    TraitSpelling{.name = "__is_reference",
                  .trait = TypeTraitKind::IsReference},
    TraitSpelling{.name = "__is_function", .trait = TypeTraitKind::IsFunction},
    TraitSpelling{.name = "__is_enum", .trait = TypeTraitKind::IsEnum},
    TraitSpelling{.name = "__is_scoped_enum",
                  .trait = TypeTraitKind::IsScopedEnum},
    TraitSpelling{.name = "__is_class", .trait = TypeTraitKind::IsClass},
    TraitSpelling{.name = "__is_union", .trait = TypeTraitKind::IsUnion},
    TraitSpelling{.name = "__is_member_pointer",
                  .trait = TypeTraitKind::IsMemberPointer},
    TraitSpelling{.name = "__is_member_function_pointer",
                  .trait = TypeTraitKind::IsMemberFunctionPointer},
    TraitSpelling{.name = "__is_member_object_pointer",
                  .trait = TypeTraitKind::IsMemberObjectPointer},
    TraitSpelling{.name = "__is_fundamental",
                  .trait = TypeTraitKind::IsFundamental},
    TraitSpelling{.name = "__is_scalar", .trait = TypeTraitKind::IsScalar},
    TraitSpelling{.name = "__is_compound", .trait = TypeTraitKind::IsCompound},
    TraitSpelling{.name = "__is_object", .trait = TypeTraitKind::IsObject},
    TraitSpelling{.name = "__is_const", .trait = TypeTraitKind::IsConst},
    TraitSpelling{.name = "__is_volatile", .trait = TypeTraitKind::IsVolatile},
    TraitSpelling{.name = "__is_signed", .trait = TypeTraitKind::IsSigned},
    TraitSpelling{.name = "__is_unsigned", .trait = TypeTraitKind::IsUnsigned},
    TraitSpelling{.name = "__array_rank", .trait = TypeTraitKind::ArrayRank},
    TraitSpelling{.name = "__is_trivial", .trait = TypeTraitKind::IsTrivial},
    TraitSpelling{.name = "__is_trivially_copyable",
                  .trait = TypeTraitKind::IsTriviallyCopyable},
    TraitSpelling{.name = "__is_trivially_destructible",
                  .trait = TypeTraitKind::IsTriviallyDestructible},
    TraitSpelling{.name = "__is_standard_layout",
                  .trait = TypeTraitKind::IsStandardLayout},
    TraitSpelling{.name = "__is_pod", .trait = TypeTraitKind::IsPod},
    TraitSpelling{.name = "__is_literal", .trait = TypeTraitKind::IsLiteral},
    /* (clang's other spellings of a trait) */
    TraitSpelling{.name = "__is_literal_type",
                  .trait = TypeTraitKind::IsLiteral},
    TraitSpelling{.name = "__is_aggregate",
                  .trait = TypeTraitKind::IsAggregate},
    TraitSpelling{.name = "__is_empty", .trait = TypeTraitKind::IsEmpty},
    TraitSpelling{.name = "__is_polymorphic",
                  .trait = TypeTraitKind::IsPolymorphic},
    TraitSpelling{.name = "__is_abstract", .trait = TypeTraitKind::IsAbstract},
    TraitSpelling{.name = "__is_final", .trait = TypeTraitKind::IsFinal},
    TraitSpelling{.name = "__has_virtual_destructor",
                  .trait = TypeTraitKind::HasVirtualDestructor},
    TraitSpelling{.name = "__is_destructible",
                  .trait = TypeTraitKind::IsDestructible},
    TraitSpelling{.name = "__is_nothrow_destructible",
                  .trait = TypeTraitKind::IsNothrowDestructible},
    TraitSpelling{.name = "__is_same", .trait = TypeTraitKind::IsSame},
    TraitSpelling{.name = "__is_same_as", .trait = TypeTraitKind::IsSame},
};

static Optional<TypeTraitKind> trait_named(const char *s, size_t n)
{
    for (const TraitSpelling &k : trait_names)
        if (strlen(k.name) == n && memcmp(k.name, s, n) == 0)
            return k.trait;
    return none_value;
}

/* a type with its array extents taken off ([basic.types]/9: "Scalar
   types, trivial class types ([class.prop]), arrays of such types and
   cv-qualified versions of these types are collectively called trivial
   types", and so for the other properties) */
struct WithoutExtents {
    Type element;
    bool array = false, unbounded = false;
};
static WithoutExtents without_extents(Type t)
{
    WithoutExtents w{.element = t};
    while (auto array = w.element.as_array()) {
        if (!w.array && !array->has_bound())
            w.unbounded = true;
        w.array = true;
        w.element = array->element();
    }
    return w;
}

/* [basic.types]/1: "A class that has been declared but not defined ... is
   an incompletely-defined object type"; [impl.clang] which traits require
   a complete class (clang's "incomplete type 'T' used in type trait
   expression"), each named: an array's element, except where an array of
   unknown bound is answered without it, or the type itself */
enum class Completeness : uint8_t {
    None,
    Element,
    BoundedElement,
    Itself,
};
static Completeness completeness(TypeTraitKind trait)
{
    switch (trait) {
    case TypeTraitKind::IsTrivial:
    case TypeTraitKind::IsTriviallyCopyable:
    case TypeTraitKind::IsStandardLayout:
    case TypeTraitKind::IsPod:
    case TypeTraitKind::IsLiteral:
    case TypeTraitKind::HasVirtualDestructor:
        return Completeness::Element;
    case TypeTraitKind::IsTriviallyDestructible:
    case TypeTraitKind::IsDestructible:
    case TypeTraitKind::IsNothrowDestructible:
        return Completeness::BoundedElement;
    case TypeTraitKind::IsAggregate:
    case TypeTraitKind::IsEmpty:
    case TypeTraitKind::IsPolymorphic:
    case TypeTraitKind::IsAbstract:
    case TypeTraitKind::IsFinal:
        return Completeness::Itself;
    case TypeTraitKind::IsVoid:
    case TypeTraitKind::IsIntegral:
    case TypeTraitKind::IsFloatingPoint:
    case TypeTraitKind::IsArithmetic:
    case TypeTraitKind::IsArray:
    case TypeTraitKind::IsBoundedArray:
    case TypeTraitKind::IsUnboundedArray:
    case TypeTraitKind::IsPointer:
    case TypeTraitKind::IsLvalueReference:
    case TypeTraitKind::IsRvalueReference:
    case TypeTraitKind::IsReference:
    case TypeTraitKind::IsFunction:
    case TypeTraitKind::IsEnum:
    case TypeTraitKind::IsScopedEnum:
    case TypeTraitKind::IsClass:
    case TypeTraitKind::IsUnion:
    case TypeTraitKind::IsMemberPointer:
    case TypeTraitKind::IsMemberFunctionPointer:
    case TypeTraitKind::IsMemberObjectPointer:
    case TypeTraitKind::IsFundamental:
    case TypeTraitKind::IsScalar:
    case TypeTraitKind::IsCompound:
    case TypeTraitKind::IsObject:
    case TypeTraitKind::IsConst:
    case TypeTraitKind::IsVolatile:
    case TypeTraitKind::IsSigned:
    case TypeTraitKind::IsUnsigned:
    case TypeTraitKind::ArrayRank:
    case TypeTraitKind::IsSame:
        return Completeness::None;
    }
    return Completeness::None;
}

/* the type clang names when the class whose completeness `trait` asks
   of `t` is incomplete: the class for an array's element, `t` as written
   otherwise */
static Optional<Type> incomplete_class(TypeTraitKind trait, Type t)
{
    WithoutExtents w = without_extents(t);
    Type e = w.element.unqualified();
    switch (completeness(trait)) {
    case Completeness::None:
        return none_value;
    case Completeness::Itself:
        if (w.array)
            return none_value;
        break;
    case Completeness::BoundedElement:
        if (w.unbounded)
            return none_value;
        break;
    case Completeness::Element:
        if (e.as_class() && !e.is_complete())
            return e;
        return none_value;
    }
    if (e.as_class() && !e.is_complete())
        return t;
    return none_value;
}

/* the answer of a trait of one type */
static uint64_t answer(Context &context, TypeTraitKind trait, Type t)
{
    /* (an array's cv-qualifiers are its elements', [basic.type.qualifier]/3:
       it is its own unqualified type here) */
    Type u = t;
    if (!t.as_array())
        u = t.unqualified();
    WithoutExtents w = without_extents(t);
    Type e = w.element.unqualified();
    Optional<Class> c = e.as_class();
    if (w.array)
        c = none_value;
    bool is_void = u.is_void();
    bool reference = static_cast<bool>(u.as_reference());
    bool function = static_cast<bool>(u.as_function_type());
    bool is_union = false;
    if (auto k = u.as_class())
        is_union = k->key() == ClassKey::Union;
    /* [basic.fundamental]/15: void, std::nullptr_t and the arithmetic
       types */
    bool fundamental = u.fundamental_type() != FundamentalType::None;
    /* (of a scalar and of a class of the model: trivial, [basic.types]/9;
       a function, a reference and void are not object types) */
    bool object = !function && !reference && !is_void;
    switch (trait) {
    case TypeTraitKind::IsVoid:
        return is_void;
    case TypeTraitKind::IsIntegral:
        return u.is_integral();
    case TypeTraitKind::IsFloatingPoint:
        return u.is_floating_point();
    case TypeTraitKind::IsArithmetic:
        return u.is_arithmetic();
    case TypeTraitKind::IsArray:
        return static_cast<bool>(u.as_array());
    case TypeTraitKind::IsBoundedArray:
        return u.as_array() && u.as_array()->has_bound();
    case TypeTraitKind::IsUnboundedArray:
        return u.as_array() && !u.as_array()->has_bound();
    case TypeTraitKind::IsPointer:
        return static_cast<bool>(u.as_pointer());
    case TypeTraitKind::IsLvalueReference:
        return reference && u.as_reference()->is_lvalue();
    case TypeTraitKind::IsRvalueReference:
        return reference && !u.as_reference()->is_lvalue();
    case TypeTraitKind::IsReference:
        return reference;
    case TypeTraitKind::IsFunction:
        return function;
    /* (no enumeration or member pointer in the model yet) */
    case TypeTraitKind::IsEnum:
    case TypeTraitKind::IsScopedEnum:
    case TypeTraitKind::IsMemberPointer:
    case TypeTraitKind::IsMemberFunctionPointer:
    case TypeTraitKind::IsMemberObjectPointer:
        return false;
    case TypeTraitKind::IsClass:
        return u.as_class() && !is_union;
    case TypeTraitKind::IsUnion:
        return is_union;
    case TypeTraitKind::IsFundamental:
        return fundamental;
    case TypeTraitKind::IsScalar:
        return u.is_scalar();
    /* [basic.compound]/1 */
    case TypeTraitKind::IsCompound:
        return !fundamental;
    /* [basic.types]/8: "An object type is a (possibly cv-qualified) type
       that is not a function type, not a reference type, and not cv
       void." */
    case TypeTraitKind::IsObject:
        return object;
    /* [basic.type.qualifier]/3: an array's cv-qualifiers are its
       elements' */
    case TypeTraitKind::IsConst:
        return w.element.is_const();
    case TypeTraitKind::IsVolatile:
        return w.element.is_volatile();
    /* [meta.unary.prop] is_signed: "If is_arithmetic_v<T> is true, the
       same result as T(-1) < T(0); otherwise, false" */
    case TypeTraitKind::IsSigned:
        return u.is_floating_point() ||
               (u.is_integral() &&
                u.fundamental_type() != FundamentalType::Bool &&
                context.is_signed(u.fundamental_type()));
    case TypeTraitKind::IsUnsigned:
        return u.is_integral() &&
               (u.fundamental_type() == FundamentalType::Bool ||
                !context.is_signed(u.fundamental_type()));
    /* [meta.unary.prop.query] rank: the number of dimensions */
    case TypeTraitKind::ArrayRank: {
        uint64_t rank = 0;
        Type k = u;
        while (auto array = k.as_array()) {
            k = array->element();
            rank++;
        }
        return rank;
    }
    /* [class.prop]/1, /2: trivially copyable and trivial classes; a scalar
       is ([basic.types]/9) */
    case TypeTraitKind::IsTrivial:
    case TypeTraitKind::IsTriviallyCopyable:
        return object;
    case TypeTraitKind::IsStandardLayout:
        if (c)
            return c->is_standard_layout();
        return object;
    case TypeTraitKind::IsPod:
        return object && (!c || c->is_standard_layout());
    /* [basic.types]/10: void, a scalar, a reference, an array of literal
       type, a literal class (of the model, its members' types are) */
    case TypeTraitKind::IsLiteral:
        return !function;
    /* [dcl.init.aggr]/1: an array, or a class with "no private or
       protected direct non-static data members" (and no user-declared
       constructor, virtual function or base class: not in the model) */
    case TypeTraitKind::IsAggregate:
        if (u.as_array())
            return true;
        if (auto k = u.as_class())
            return (k->data_member_access() &
                    ~static_cast<uint8_t>(MemberAccess::Public)) == 0;
        return false;
    /* [meta.unary.prop] is_empty: "T is a class type, but not a union type,
       with no non-static data members other than subobjects of zero size"
       (no virtual function or base class in the model) */
    case TypeTraitKind::IsEmpty:
        return c && !is_union && !u.as_array() && c->data_member_access() == 0;
    /* (no virtual function, abstract class or class-virt-specifier in the
       model) */
    case TypeTraitKind::IsPolymorphic:
    case TypeTraitKind::IsAbstract:
    case TypeTraitKind::IsFinal:
    case TypeTraitKind::HasVirtualDestructor:
        return false;
    /* [meta.unary.prop] is_destructible: "Either T is a reference type, or
       T is a complete object type for which the expression
       declval<U&>().~U() is well-formed"; a class of the model's
       destructor is trivial and does not throw */
    case TypeTraitKind::IsTriviallyDestructible:
    case TypeTraitKind::IsDestructible:
    case TypeTraitKind::IsNothrowDestructible:
        return !function && !is_void && !w.unbounded;
    case TypeTraitKind::IsSame:
        break;
    }
    return false;
}

/* the type-id a clang-type-trait-argument is, if it is one */
static Optional<SyntaxElement> trait_type_id(SyntaxElement argument)
{
    if (argument.is_token())
        return none_value;
    if (argument.kind() == SyntaxKind::TypeId)
        return argument;
    SyntaxElement first = *argument.elements().begin();
    if (first.is_token() || first.kind() != SyntaxKind::TypeId)
        return none_value;
    return first;
}

const char *type_trait_keyword(TypeTraitKind trait)
{
    for (const TraitSpelling &k : trait_names)
        if (k.trait == trait)
            return k.name;
    return "";
}

Analysed<Expression>
ExpressionRules::type_trait(ClangTypeTraitExpression written)
{
    std::array<SyntaxElement, 2> argument{};
    SyntaxElement keyword = syntax::type_trait_keyword(written);
    uint32_t arguments = syntax::type_trait_arguments(written, argument);
    std::array<char, 64> text{};
    common::Buffer spelled{};
    buffer_fixed(&spelled, text.data(), text.size());
    size_t length = context.spelling(keyword, &spelled);
    Optional<TypeTraitKind> trait;
    if (!spelled.failed)
        trait = trait_named(spelled.p, length);
    if (!trait)
        return context.not_yet(written, "ext:clang_type_traits",
                               "this type trait");
    uint32_t arity = 1;
    if (*trait == TypeTraitKind::IsSame)
        arity = 2;
    /* [impl.clang] how many arguments each takes is not grammar */
    if (arguments != arity)
        return wrong_arity(keyword, arity, arguments);
    std::array<Type, 2> types = {Type::fundamental(FundamentalType::Void),
                                 Type::fundamental(FundamentalType::Void)};
    DeclarationRules declarations(context);
    for (uint32_t i = 0; i < arity; i++) {
        auto id = trait_type_id(argument[i]);
        if (!id)
            return context.not_yet(argument[i], "ext:clang_type_traits",
                                   "a type trait of an expression");
        auto type = declarations.type_id(*id);
        if (!type)
            return type.failure();
        if (auto array = type->as_array(); array && array->is_variable())
            return context.not_yet(*id, "ext:clang_vla",
                                   "a type trait of a variable length array");
        types[i] = *type;
    }
    Location at = context.location(keyword);
    TypeTraitKind which = *trait;
    if (*trait == TypeTraitKind::IsSame)
        return context.type_trait(at, Type::fundamental(FundamentalType::Bool),
                                  types[0] == types[1], which,
                                  {types.data(), 2});
    if (auto named = incomplete_class(*trait, types[0])) {
        Failed failed = context.ill_formed(
            keyword, "ext:clang_type_traits",
            "incomplete type '{}' used in type trait expression", *named);
        Type c = without_extents(*named).element.unqualified();
        context.note(c.as_class()->where(), "forward declaration of '{}'", c);
        return failed;
    }
    Type result = Type::fundamental(FundamentalType::Bool);
    if (*trait == TypeTraitKind::ArrayRank)
        result = Type::fundamental(context.size_type());
    return context.type_trait(
        at, result, static_cast<uint32_t>(answer(context, *trait, types[0])),
        which, {types.data(), 1});
}

/* clang: "type trait requires N argument(s); have M argument(s)" */
Failed ExpressionRules::wrong_arity(SyntaxElement keyword, uint32_t arity,
                                    uint32_t given)
{
    const char *required = "arguments";
    if (arity == 1)
        required = "argument";
    const char *had = "arguments";
    if (given == 1)
        had = "argument";
    return context.ill_formed(keyword, "ext:clang_type_traits",
                              "type trait requires {} {}; have {} {}",
                              common::Int128{arity}, required,
                              common::Int128{given}, had);
}

} // namespace cplusplus::sema2
