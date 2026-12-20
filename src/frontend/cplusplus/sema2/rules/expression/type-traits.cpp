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

enum class Trait : uint8_t {
    /* of a type's category ([meta.unary.cat], [meta.unary.comp],
       [meta.unary.prop]) */
    IsVoid,
    IsIntegral,
    IsFloatingPoint,
    IsArithmetic,
    IsArray,
    IsBoundedArray,
    IsUnboundedArray,
    IsPointer,
    IsLvalueReference,
    IsRvalueReference,
    IsReference,
    IsFunction,
    IsEnum,
    IsScopedEnum,
    IsClass,
    IsUnion,
    IsMemberPointer,
    IsMemberFunctionPointer,
    IsMemberObjectPointer,
    IsFundamental,
    IsScalar,
    IsCompound,
    IsObject,
    IsConst,
    IsVolatile,
    IsSigned,
    IsUnsigned,
    ArrayRank,
    /* of a class's properties ([class.prop], [basic.types]) */
    IsTrivial,
    IsTriviallyCopyable,
    IsTriviallyDestructible,
    IsStandardLayout,
    IsPod,
    IsLiteral,
    IsAggregate,
    IsEmpty,
    IsPolymorphic,
    IsAbstract,
    IsFinal,
    HasVirtualDestructor,
    IsDestructible,
    IsNothrowDestructible,
    /* [meta.rel] */
    IsSame,
};

/* the keywords: clang's spellings of each trait (the first, the one its
   printer gives) */
struct TraitSpelling {
    const char *name;
    Trait trait;
};
static constexpr std::array trait_names = {
    TraitSpelling{.name = "__is_void", .trait = Trait::IsVoid},
    TraitSpelling{.name = "__is_integral", .trait = Trait::IsIntegral},
    TraitSpelling{.name = "__is_floating_point",
                  .trait = Trait::IsFloatingPoint},
    TraitSpelling{.name = "__is_arithmetic", .trait = Trait::IsArithmetic},
    TraitSpelling{.name = "__is_array", .trait = Trait::IsArray},
    TraitSpelling{.name = "__is_bounded_array", .trait = Trait::IsBoundedArray},
    TraitSpelling{.name = "__is_unbounded_array",
                  .trait = Trait::IsUnboundedArray},
    TraitSpelling{.name = "__is_pointer", .trait = Trait::IsPointer},
    TraitSpelling{.name = "__is_lvalue_reference",
                  .trait = Trait::IsLvalueReference},
    TraitSpelling{.name = "__is_rvalue_reference",
                  .trait = Trait::IsRvalueReference},
    TraitSpelling{.name = "__is_reference", .trait = Trait::IsReference},
    TraitSpelling{.name = "__is_function", .trait = Trait::IsFunction},
    TraitSpelling{.name = "__is_enum", .trait = Trait::IsEnum},
    TraitSpelling{.name = "__is_scoped_enum", .trait = Trait::IsScopedEnum},
    TraitSpelling{.name = "__is_class", .trait = Trait::IsClass},
    TraitSpelling{.name = "__is_union", .trait = Trait::IsUnion},
    TraitSpelling{.name = "__is_member_pointer",
                  .trait = Trait::IsMemberPointer},
    TraitSpelling{.name = "__is_member_function_pointer",
                  .trait = Trait::IsMemberFunctionPointer},
    TraitSpelling{.name = "__is_member_object_pointer",
                  .trait = Trait::IsMemberObjectPointer},
    TraitSpelling{.name = "__is_fundamental", .trait = Trait::IsFundamental},
    TraitSpelling{.name = "__is_scalar", .trait = Trait::IsScalar},
    TraitSpelling{.name = "__is_compound", .trait = Trait::IsCompound},
    TraitSpelling{.name = "__is_object", .trait = Trait::IsObject},
    TraitSpelling{.name = "__is_const", .trait = Trait::IsConst},
    TraitSpelling{.name = "__is_volatile", .trait = Trait::IsVolatile},
    TraitSpelling{.name = "__is_signed", .trait = Trait::IsSigned},
    TraitSpelling{.name = "__is_unsigned", .trait = Trait::IsUnsigned},
    TraitSpelling{.name = "__array_rank", .trait = Trait::ArrayRank},
    TraitSpelling{.name = "__is_trivial", .trait = Trait::IsTrivial},
    TraitSpelling{.name = "__is_trivially_copyable",
                  .trait = Trait::IsTriviallyCopyable},
    TraitSpelling{.name = "__is_trivially_destructible",
                  .trait = Trait::IsTriviallyDestructible},
    TraitSpelling{.name = "__is_standard_layout",
                  .trait = Trait::IsStandardLayout},
    TraitSpelling{.name = "__is_pod", .trait = Trait::IsPod},
    TraitSpelling{.name = "__is_literal", .trait = Trait::IsLiteral},
    /* (clang's other spellings of a trait) */
    TraitSpelling{.name = "__is_literal_type", .trait = Trait::IsLiteral},
    TraitSpelling{.name = "__is_aggregate", .trait = Trait::IsAggregate},
    TraitSpelling{.name = "__is_empty", .trait = Trait::IsEmpty},
    TraitSpelling{.name = "__is_polymorphic", .trait = Trait::IsPolymorphic},
    TraitSpelling{.name = "__is_abstract", .trait = Trait::IsAbstract},
    TraitSpelling{.name = "__is_final", .trait = Trait::IsFinal},
    TraitSpelling{.name = "__has_virtual_destructor",
                  .trait = Trait::HasVirtualDestructor},
    TraitSpelling{.name = "__is_destructible", .trait = Trait::IsDestructible},
    TraitSpelling{.name = "__is_nothrow_destructible",
                  .trait = Trait::IsNothrowDestructible},
    TraitSpelling{.name = "__is_same", .trait = Trait::IsSame},
    TraitSpelling{.name = "__is_same_as", .trait = Trait::IsSame},
};

static Optional<Trait> trait_named(const char *s, size_t n)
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

/* [class.prop]/3: a standard-layout class "has the same access control
   ([class.access]) for all non-static data members" and members of
   standard-layout types (its other conditions: no virtual function or
   base class, which the model has not) */
static bool standard_layout(Class c)
{
    uint8_t access = c.data_member_access();
    bool standard = (access & (access - 1)) == 0;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type e = without_extents(member->type()).element;
        if (auto inner = e.unqualified().as_class())
            standard = standard && standard_layout(*inner);
    }
    return standard;
}

/* [basic.types]/1: "A class that has been declared but not defined ... is
   an incompletely-defined object type"; which traits require a complete
   class (clang's "incomplete type 'T' used in type trait expression") */
static bool needs_complete_class(Trait trait)
{
    return trait >= Trait::IsTrivial && trait <= Trait::IsNothrowDestructible;
}

/* the answer of a trait of one type */
static uint64_t answer(Context &context, Trait trait, Type t)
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
    case Trait::IsVoid:
        return is_void;
    case Trait::IsIntegral:
        return u.is_integral();
    case Trait::IsFloatingPoint:
        return u.is_floating_point();
    case Trait::IsArithmetic:
        return u.is_arithmetic();
    case Trait::IsArray:
        return static_cast<bool>(u.as_array());
    case Trait::IsBoundedArray:
        return u.as_array() && u.as_array()->has_bound();
    case Trait::IsUnboundedArray:
        return u.as_array() && !u.as_array()->has_bound();
    case Trait::IsPointer:
        return static_cast<bool>(u.as_pointer());
    case Trait::IsLvalueReference:
        return reference && u.as_reference()->is_lvalue();
    case Trait::IsRvalueReference:
        return reference && !u.as_reference()->is_lvalue();
    case Trait::IsReference:
        return reference;
    case Trait::IsFunction:
        return function;
    /* (no enumeration or member pointer in the model yet) */
    case Trait::IsEnum:
    case Trait::IsScopedEnum:
    case Trait::IsMemberPointer:
    case Trait::IsMemberFunctionPointer:
    case Trait::IsMemberObjectPointer:
        return false;
    case Trait::IsClass:
        return u.as_class() && !is_union;
    case Trait::IsUnion:
        return is_union;
    case Trait::IsFundamental:
        return fundamental;
    case Trait::IsScalar:
        return u.is_scalar();
    /* [basic.compound]/1 */
    case Trait::IsCompound:
        return !fundamental;
    /* [basic.types]/8: "An object type is a (possibly cv-qualified) type
       that is not a function type, not a reference type, and not cv
       void." */
    case Trait::IsObject:
        return object;
    /* [basic.type.qualifier]/3: an array's cv-qualifiers are its
       elements' */
    case Trait::IsConst:
        return w.element.is_const();
    case Trait::IsVolatile:
        return w.element.is_volatile();
    /* [meta.unary.prop] is_signed: "If is_arithmetic_v<T> is true, the
       same result as T(-1) < T(0); otherwise, false" */
    case Trait::IsSigned:
        return u.is_floating_point() ||
               (u.is_integral() &&
                u.fundamental_type() != FundamentalType::Bool &&
                context.is_signed(u.fundamental_type()));
    case Trait::IsUnsigned:
        return u.is_integral() &&
               (u.fundamental_type() == FundamentalType::Bool ||
                !context.is_signed(u.fundamental_type()));
    /* [meta.unary.prop.query] rank: the number of dimensions */
    case Trait::ArrayRank: {
        uint64_t rank = 0;
        for (Type k = u; auto array = k.as_array(); k = array->element())
            rank++;
        return rank;
    }
    /* [class.prop]/1, /2: trivially copyable and trivial classes; a scalar
       is ([basic.types]/9) */
    case Trait::IsTrivial:
    case Trait::IsTriviallyCopyable:
        return object;
    case Trait::IsStandardLayout:
        if (c)
            return standard_layout(*c);
        return object;
    case Trait::IsPod:
        return object && (!c || standard_layout(*c));
    /* [basic.types]/10: void, a scalar, a reference, an array of literal
       type, a literal class (of the model, its members' types are) */
    case Trait::IsLiteral:
        return !function;
    /* [dcl.init.aggr]/1: an array, or a class with "no private or
       protected direct non-static data members" (and no user-declared
       constructor, virtual function or base class: not in the model) */
    case Trait::IsAggregate:
        if (u.as_array())
            return true;
        if (auto k = u.as_class())
            return (k->data_member_access() &
                    ~static_cast<uint8_t>(MemberAccess::Public)) == 0;
        return false;
    /* [meta.unary.prop] is_empty: "T is a class type, but not a union type,
       with no non-static data members other than subobjects of zero size"
       (no virtual function or base class in the model) */
    case Trait::IsEmpty:
        return c && !is_union && !u.as_array() && c->data_member_access() == 0;
    /* (no virtual function, abstract class or class-virt-specifier in the
       model) */
    case Trait::IsPolymorphic:
    case Trait::IsAbstract:
    case Trait::IsFinal:
    case Trait::HasVirtualDestructor:
        return false;
    /* [meta.unary.prop] is_destructible: "Either T is a reference type, or
       T is a complete object type for which the expression
       declval<U&>().~U() is well-formed"; a class of the model's
       destructor is trivial and does not throw */
    case Trait::IsTriviallyDestructible:
    case Trait::IsDestructible:
    case Trait::IsNothrowDestructible:
        return !function && !is_void && !w.unbounded;
    case Trait::IsSame:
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

const char *type_trait_keyword(uint8_t trait)
{
    for (const TraitSpelling &k : trait_names)
        if (static_cast<uint8_t>(k.trait) == trait)
            return k.name;
    return "";
}

Analysed<Expression>
ExpressionRules::type_trait(ClangTypeTraitExpression written)
{
    /* the keyword, '(', the arguments with their commas, ')' */
    std::array<SyntaxElement, 2> argument{};
    SyntaxElement keyword;
    uint32_t elements = 0, arguments = 0;
    for (SyntaxElement e : written.elements()) {
        if (elements == 0)
            keyword = e;
        else if (elements % 2 == 0) {
            if (arguments < argument.size())
                argument[arguments] = e;
            arguments++;
        }
        elements++;
    }
    std::array<char, 64> text{};
    common::Buffer spelled{};
    buffer_fixed(&spelled, text.data(), text.size());
    size_t length = context.spelling(keyword, &spelled);
    Optional<Trait> trait;
    if (!spelled.failed)
        trait = trait_named(spelled.p, length);
    if (!trait)
        return context.not_yet(written, "ext:clang_type_traits",
                               "this type trait");
    uint32_t arity = 1;
    if (*trait == Trait::IsSame)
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
    auto which = static_cast<uint8_t>(*trait);
    if (*trait == Trait::IsSame)
        return context.type_trait(at, Type::fundamental(FundamentalType::Bool),
                                  types[0] == types[1], which,
                                  {types.data(), 2});
    if (needs_complete_class(*trait)) {
        Type e = without_extents(types[0]).element.unqualified();
        if (auto c = e.as_class(); c && !e.is_complete()) {
            Failed failed = context.ill_formed(
                keyword, "ext:clang_type_traits",
                "incomplete type '{}' used in type trait expression", e);
            context.note(c->where(), "forward declaration of '{}'", e);
            return failed;
        }
    }
    Type result = Type::fundamental(FundamentalType::Bool);
    if (*trait == Trait::ArrayRank)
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
