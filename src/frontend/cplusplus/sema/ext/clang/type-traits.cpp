/*
 * type-traits.cpp: [ext:clang_type_traits] (clang Language Extensions,
 * Type Trait Primitives): the compiler's answers to <type_traits>'
 * questions, which libstdc++ and libc++ use when __has_builtin says they
 * exist.
 *
 *     primary-expression:
 *         clang-type-trait-expression
 *
 *     clang-type-trait-expression:
 *         clang-type-trait ( clang-type-trait-argument-list )
 *
 *     clang-type-trait-argument-list:
 *         clang-type-trait-argument
 *         clang-type-trait-argument-list , clang-type-trait-argument
 *
 *     clang-type-trait-argument:
 *         type-id ..._opt
 *         assignment-expression ..._opt
 *
 *     simple-type-specifier:
 *         clang-type-transformation
 *
 *     clang-type-transformation:
 *         clang-type-transformation-keyword ( type-id )
 *
 * The keywords are extension-keywords.inc's type_trait and
 * type_transformation rows.  Most traits take type-ids; __array_extent's
 * second argument, __is_lvalue_expr's and __is_rvalue_expr's are
 * expressions: an argument is a type-id when the tokens can be one
 * ([dcl.ambig.res]/2's rule).  How many arguments each takes is not
 * grammar.  With clang_type_trait_names the keyword is an identifier when
 * no '(' follows (parse/token-stream.cpp).
 */
#include "common/int128.h"
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/* the transformations: clang's rules for each (Language Extensions,
   "Type Trait Primitives"; libc++ spells <type_traits> with them) */
enum class Transformation : uint8_t {
    None,
    RemoveCv,
    RemoveConst,
    RemoveVolatile,
    RemoveRestrict,
    RemoveCvref,
    RemoveReference,
    RemovePointer,
    RemoveExtent,
    RemoveAllExtents,
    AddPointer,
    AddLvalueReference,
    AddRvalueReference,
    Decay,
    MakeSigned,
    MakeUnsigned,
    UnderlyingType,
};

/* whether the n bytes at s spell the keyword k */
static bool trait_spelled(const char *s, size_t n, const char *k)
{
    return strlen(k) == n && !memcmp(k, s, n);
}

static Transformation transformation_named(const char *s, size_t n)
{
    static const struct {
        const char *name;
        Transformation which;
    } names[] = {
        {.name = "__remove_cv", .which = Transformation::RemoveCv},
        {.name = "__remove_const", .which = Transformation::RemoveConst},
        {.name = "__remove_volatile", .which = Transformation::RemoveVolatile},
        {.name = "__remove_restrict", .which = Transformation::RemoveRestrict},
        {.name = "__remove_cvref", .which = Transformation::RemoveCvref},
        {.name = "__remove_reference_t",
         .which = Transformation::RemoveReference},
        {.name = "__remove_pointer", .which = Transformation::RemovePointer},
        {.name = "__remove_extent", .which = Transformation::RemoveExtent},
        {.name = "__remove_all_extents",
         .which = Transformation::RemoveAllExtents},
        {.name = "__add_pointer", .which = Transformation::AddPointer},
        {.name = "__add_lvalue_reference",
         .which = Transformation::AddLvalueReference},
        {.name = "__add_rvalue_reference",
         .which = Transformation::AddRvalueReference},
        {.name = "__decay", .which = Transformation::Decay},
        {.name = "__make_signed", .which = Transformation::MakeSigned},
        {.name = "__make_unsigned", .which = Transformation::MakeUnsigned},
        {.name = "__underlying_type", .which = Transformation::UnderlyingType},
    };
    for (const auto &k : names)
        if (trait_spelled(s, n, k.name))
            return k.which;
    return Transformation::None;
}

/* [ext:clang_type_traits] clang-type-transformation: the type it
   denotes; one of a dependent operand is a dependent type, the same for
   the same keyword and operand ([temp.over.link]), and a template's
   instantiation analyses it again with its arguments */
AnalysisResult
SemanticAnalysis::clang_type_transformation(ClangTypeTransformation n,
                                            QualifiedType &type)
{
    TokenIndex keyword = first_element(n.elements()).token();
    OwnedBuffer written;
    tokens.spelling(keyword, written.get());
    Transformation which = transformation_named(written.data(), written.size());
    if (which == Transformation::None)
        return not_supported_because(
            n, "ext.clang",
            "a type transformation builtin with an unknown name");
    VTRY_VALUE(t, type_id(first_element(n.elements(2))));
    if (depends_on_template_parameter(t)) {
        /* (the keyword's name as an identifier: a keyword token has
           none of its own) */
        uint32_t name =
            tokens.pp.identifier(written.data(), written.size()) + 1;
        /* the operand: its type and cv-qualifiers */
        uint64_t operand = (static_cast<uint64_t>(t.cv().raw()) << 32) |
                           t.unqualified().index();
        type = QualifiedType::make(
            dependent_type(type_transformations,
                           type_transformations_by_operand,
                           Entity::Kind::TypeTransformation, name, operand),
            cv_none);
        return AnalysisResult::WellFormed;
    }
    const struct Type *k = &type_table[t.unqualified()];
    bool reference = k->kind == Type::Kind::LvalueReference ||
                     k->kind == Type::Kind::RvalueReference;
    bool is_void = k->kind == Type::Kind::Fundamental &&
                   k->fundamental == FundamentalType::Void;
    /* [basic.type.qualifier]/3: "An array type whose elements are
       cv-qualified is also considered to have the same cv-qualifications
       as its elements": removing them from the array removes them from its
       elements (std::remove_const_t<const char[2]> is char[2]) */
    auto strip = [&](auto &self, QualifiedType q,
                     Qualifiers removed) -> QualifiedType {
        const struct Type &a = type_table[q.unqualified()];
        if (a.kind == Type::Kind::Array && !a.entity && !a.variable_bound) {
            QualifiedType element = self(self, a.operand, removed);
            if (element == a.operand)
                return q;
            if (a.bound_known)
                return QualifiedType::make(
                    type_table.array_of(element, a.bound),
                    q.cv().without(removed));
            return QualifiedType::make(
                type_table.array_of_unknown_bound_of(element),
                q.cv().without(removed));
        }
        return QualifiedType::make(q.unqualified(), q.cv().without(removed));
    };
    switch (which) {
    case Transformation::RemoveCv:
        type = strip(strip, t, cv_const | cv_volatile);
        break;
    case Transformation::RemoveConst:
        type = strip(strip, t, cv_const);
        break;
    case Transformation::RemoveVolatile:
        type = strip(strip, t, cv_volatile);
        break;
    case Transformation::RemoveRestrict:
        type =
            QualifiedType::make(t.unqualified(), t.cv().without(cv_restrict));
        break;
    case Transformation::RemoveReference:
    case Transformation::RemoveCvref:
        type = t;
        if (reference)
            type = k->operand;
        if (which == Transformation::RemoveCvref)
            type = strip(strip, type, cv_const | cv_volatile);
        break;
    case Transformation::RemovePointer:
        type = t;
        if (k->kind == Type::Kind::Pointer)
            type = k->operand;
        break;
    case Transformation::RemoveExtent:
        type = t;
        if (k->kind == Type::Kind::Array)
            type = k->operand;
        break;
    case Transformation::RemoveAllExtents:
        type = t;
        while (type_table[type.unqualified()].kind == Type::Kind::Array)
            type = type_table[type.unqualified()].operand;
        break;
    case Transformation::AddPointer:
        type = t;
        if (reference)
            type =
                QualifiedType::make(type_table.pointer_to(k->operand), cv_none);
        else
            type = QualifiedType::make(type_table.pointer_to(t), cv_none);
        break;
    case Transformation::AddLvalueReference:
        type = t;
        if (reference)
            type = QualifiedType::make(
                type_table.lvalue_reference_to(k->operand), cv_none);
        else if (!is_void)
            type =
                QualifiedType::make(type_table.lvalue_reference_to(t), cv_none);
        break;
    case Transformation::AddRvalueReference:
        type = t;
        if (!reference && !is_void)
            type =
                QualifiedType::make(type_table.rvalue_reference_to(t), cv_none);
        break;
    case Transformation::Decay:
        type = decayed(t);
        break;
    case Transformation::MakeSigned:
    case Transformation::MakeUnsigned:
        return changed_signedness(n, t, which == Transformation::MakeSigned,
                                  type);
    case Transformation::UnderlyingType: {
        /* [meta.trans.other] underlying_type: "the underlying type of T"
           ([dcl.enum]/5, /7), cv-unqualified; "Mandates: T is a complete
           enumeration type" (clang: an error otherwise) */
        if (k->kind != Type::Kind::Enumeration)
            return ill_formed(n,
                              "the operand of __underlying_type is an "
                              "enumeration type",
                              "meta.trans.other");
        FundamentalType u = as_enumeration(t)->underlying();
        if (u == FundamentalType::None)
            return not_supported_because(n, "dcl.enum",
                                         "__underlying_type of an enumeration "
                                         "whose underlying type is not set");
        type = QualifiedType::make(type_table.fundamental(u), cv_none);
        break;
    }
    case Transformation::None:
        break;
    }
    return AnalysisResult::WellFormed;
}

/* [ext:clang_vla] clang takes a variable length array as a type trait's
   argument, at namespace scope too ("variable length arrays in C++ are a
   Clang extension") */
Analysed<QualifiedType> SemanticAnalysis::trait_type_id(TypeId n)
{
    variable_trait_type_id = true;
    return type_id(n);
}

static int unary_trait_named(const char *s, size_t n)
{
    static const auto names = std::to_array<const char *const>({
#define UNARY_TRAIT(kind, spelling) spelling,
#include "../../../parser/ext/clang/unary-traits.inc"
#undef UNARY_TRAIT
    });
    /* clang's other spellings of a trait */
    if (trait_spelled(s, n, "__is_sealed"))
        s = "__is_final", n = 10;
    if (trait_spelled(s, n, "__is_literal_type"))
        s = "__is_literal", n = 12;
    for (size_t i = 0; i < std::size(names); i++)
        if (trait_spelled(s, n, names[i]))
            return static_cast<int>(i);
    return -1;
}
namespace
{

/* an array type T[0] ([ext:gnu_zero_length_array]) */
bool zero_length_array(const Type &a)
{
    return a.bound_known && a.bound == 0 && !a.entity && !a.variable_bound;
}
} // namespace

bool SemanticAnalysis::unary_trait(int which, QualifiedType t, int64_t &value)
{
    const struct Type *record = &type_table[t.unqualified()];
    Type::Kind kind = record->kind;
    FundamentalType f = fundamental_of(t);
    /* [ext:clang_type_traits] __is_bitwise_cloneable: whether an object
       may be copied by its bytes (clang's isBitwiseCloneableType): every
       complete type but void, a dynamic class included; unless
       AddressSanitizer may pad a class's members (not followed) */
    if (which == static_cast<int>(UnaryTraitKind::IsBitwiseCloneable)) {
        QualifiedType e = t;
        while (type_table[e.unqualified()].kind == Type::Kind::Array)
            e = type_table[e.unqualified()].operand;
        if (type_table[e.unqualified()].kind == Type::Kind::ClassType &&
            tokens.files.behavior.address_field_padding)
            return false;
        value =
            !(kind == Type::Kind::Fundamental && f == FundamentalType::Void);
        return true;
    }
    /* [ext:clang_type_traits] the class-property traits of _Atomic(T)
       and _Complex T, as clang answers them: an atomic type is
       destructible and literal and nothing else; a complex type is as a
       scalar, but an aggregate, and without unique object
       representations */
    if ((kind == Type::Kind::Atomic || kind == Type::Kind::Complex) &&
        which >= static_cast<int>(UnaryTraitKind::IsAbstract) &&
        which != static_cast<int>(UnaryTraitKind::IsCompleteType) &&
        which != static_cast<int>(UnaryTraitKind::IsImplicitLifetime)) {
        auto w = static_cast<UnaryTraitKind>(which);
        bool scalar_like = w == UnaryTraitKind::IsTriviallyDestructible ||
                           w == UnaryTraitKind::IsDestructible ||
                           w == UnaryTraitKind::IsNothrowDestructible ||
                           w == UnaryTraitKind::IsLiteral;
        bool complex_false =
            w == UnaryTraitKind::IsAbstract ||
            w == UnaryTraitKind::IsPolymorphic ||
            w == UnaryTraitKind::IsEmpty || w == UnaryTraitKind::IsFinal ||
            w == UnaryTraitKind::HasVirtualDestructor ||
            w == UnaryTraitKind::HasUniqueObjectRepresentations;
        bool known = scalar_like || complex_false ||
                     w == UnaryTraitKind::IsAggregate ||
                     (w >= UnaryTraitKind::IsTrivial &&
                      w <= UnaryTraitKind::HasNothrowMoveAssign);
        if (!known)
            return false;
        if (kind == Type::Kind::Atomic)
            value = scalar_like;
        else
            value = !complex_false;
        return true;
    }
    if (kind == Type::Kind::Atomic || kind == Type::Kind::Complex ||
        kind == Type::Kind::None || kind == Type::Kind::Placeholder ||
        kind == Type::Kind::PackExpansion ||
        kind == Type::Kind::TemplateParameter ||
        kind == Type::Kind::Dependent || f == FundamentalType::BuiltinVaList ||
        f == FundamentalType::BuiltinVaListTag)
        return false;
    bool is_void =
        kind == Type::Kind::Fundamental && f == FundamentalType::Void;
    bool reference = kind == Type::Kind::LvalueReference ||
                     kind == Type::Kind::RvalueReference;
    bool is_union =
        kind == Type::Kind::ClassType && entity_table[record->entity].union_;
    bool member_pointer = kind == Type::Kind::PointerToMember;
    /* [basic.fundamental]/15: void, std::nullptr_t, the arithmetic types */
    bool fundamental = kind == Type::Kind::Fundamental;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    bool answer = false;
    switch (static_cast<UnaryTraitKind>(which)) {
    case UnaryTraitKind::IsVoid:
        answer = is_void;
        break;
    case UnaryTraitKind::IsIntegral:
        answer = is_integral(t);
        break;
    case UnaryTraitKind::IsFloatingPoint:
        answer = is_floating(t);
        break;
    case UnaryTraitKind::IsArithmetic:
        answer = is_arithmetic(t);
        break;
    /* [ext:clang_type_traits] __is_complete_type: not void, an array of
       unknown bound or an incomplete class (or array of one); an
       enumeration is not followed */
    case UnaryTraitKind::IsCompleteType: {
        QualifiedType e = t;
        while (type_table[e.unqualified()].kind == Type::Kind::Array) {
            if (!type_table[e.unqualified()].bound_known)
                break;
            e = type_table[e.unqualified()].operand;
        }
        const struct Type &ek = type_table[e.unqualified()];
        if (ek.kind == Type::Kind::Enumeration)
            return false;
        answer = !is_void && ek.kind != Type::Kind::Array;
        if (ek.kind == Type::Kind::ClassType) {
            require_complete(ek.entity);
            answer = entity_table[ek.entity].details().size != 0;
        }
        break;
    }
    /* [ext:gnu_zero_length_array]: clang answers false for T[0], which is
       no array of [dcl.array]/1 (its bound is greater than zero); a bound
       that is a template-parameter's (entity) is not 0 */
    case UnaryTraitKind::IsArray:
        answer = kind == Type::Kind::Array && !zero_length_array(*record);
        break;
    case UnaryTraitKind::IsBoundedArray:
        answer = kind == Type::Kind::Array && record->bound_known &&
                 !zero_length_array(*record);
        break;
    case UnaryTraitKind::IsUnboundedArray:
        answer = kind == Type::Kind::Array && !record->bound_known;
        break;
    case UnaryTraitKind::IsPointer:
        answer = kind == Type::Kind::Pointer;
        break;
    case UnaryTraitKind::IsLvalueReference:
        answer = kind == Type::Kind::LvalueReference;
        break;
    case UnaryTraitKind::IsRvalueReference:
        answer = kind == Type::Kind::RvalueReference;
        break;
    case UnaryTraitKind::IsReference:
        answer = reference;
        break;
    case UnaryTraitKind::IsFunction:
        answer = kind == Type::Kind::Function;
        break;
    case UnaryTraitKind::IsEnum:
        answer = kind == Type::Kind::Enumeration;
        break;
    case UnaryTraitKind::IsScopedEnum:
        answer = scoped_enumeration(t);
        break;
    case UnaryTraitKind::IsClass:
        answer = kind == Type::Kind::ClassType && !is_union;
        break;
    case UnaryTraitKind::IsUnion:
        answer = is_union;
        break;
    case UnaryTraitKind::IsMemberPointer:
        answer = member_pointer;
        break;
    case UnaryTraitKind::IsMemberFunctionPointer:
        answer = is_member_function_pointer(t);
        break;
    case UnaryTraitKind::IsMemberObjectPointer:
        answer = member_pointer && !is_member_function_pointer(t);
        break;
    case UnaryTraitKind::IsFundamental:
        answer = fundamental;
        break;
    /* [basic.types]/9: "Arithmetic types, enumeration types,
       pointer types, pointer-to-member types, std::nullptr_t, and
       cv-qualified versions of these types are collectively called scalar
       types." */
    case UnaryTraitKind::IsScalar:
        answer = is_arithmetic(t) || kind == Type::Kind::Enumeration ||
                 kind == Type::Kind::Pointer || member_pointer ||
                 f == FundamentalType::StdNullptrT;
        break;
    /* [basic.compound]/1 */
    case UnaryTraitKind::IsCompound:
        answer = !fundamental;
        break;
    /* [basic.types]/8: "An object type is a (possibly
       cv-qualified) type that is not a function type, not a reference
       type, and not cv void." */
    case UnaryTraitKind::IsObject:
        answer = kind != Type::Kind::Function && !reference && !is_void;
        break;
    /* an array's cv-qualifiers are its elements' ([basic.type.qualifier]/3) */
    case UnaryTraitKind::IsConst:
        answer = element_type(t).cv().has(cv_const);
        break;
    case UnaryTraitKind::IsVolatile:
        answer = element_type(t).cv().has(cv_volatile);
        break;
    /* [meta.unary.prop] is_signed: "If is_arithmetic_v<T> is true, the
       same result as T(-1) < T(0); otherwise, false" */
    case UnaryTraitKind::IsSigned:
        answer =
            is_floating(t) || (is_integral(t) && f != FundamentalType::Bool &&
                               fundamental_type_is_signed(b, f));
        break;
    case UnaryTraitKind::IsUnsigned:
        answer = is_integral(t) && (f == FundamentalType::Bool ||
                                    !fundamental_type_is_signed(b, f));
        break;
    /* ext/clang/class-traits.cpp: questions about a class's declaration */
    case UnaryTraitKind::IsAbstract:
    case UnaryTraitKind::IsPolymorphic:
    case UnaryTraitKind::IsAggregate:
    case UnaryTraitKind::IsEmpty:
    case UnaryTraitKind::IsTrivial:
    case UnaryTraitKind::IsTriviallyCopyable:
    case UnaryTraitKind::IsTriviallyDestructible:
    case UnaryTraitKind::HasTrivialDestructor:
    case UnaryTraitKind::HasVirtualDestructor:
    case UnaryTraitKind::IsDestructible:
    case UnaryTraitKind::IsNothrowDestructible:
    case UnaryTraitKind::IsFinal:
    case UnaryTraitKind::IsStandardLayout:
    case UnaryTraitKind::IsPod:
    case UnaryTraitKind::IsLiteral:
    case UnaryTraitKind::HasTrivialConstructor:
    case UnaryTraitKind::HasTrivialCopy:
    case UnaryTraitKind::HasTrivialAssign:
    case UnaryTraitKind::HasTrivialMoveConstructor:
    case UnaryTraitKind::HasTrivialMoveAssign:
    case UnaryTraitKind::HasNothrowCopy:
    case UnaryTraitKind::HasNothrowAssign:
    case UnaryTraitKind::HasNothrowConstructor:
    case UnaryTraitKind::HasNothrowMoveAssign:
    case UnaryTraitKind::HasUniqueObjectRepresentations:
    case UnaryTraitKind::IsTriviallyRelocatable:
    case UnaryTraitKind::IsCppTriviallyRelocatable:
    case UnaryTraitKind::IsTriviallyEqualityComparable:
        if (!class_property_trait(which, t, answer))
            return false;
        break;
    /* [basic.types]/9: scalar types, implicit-lifetime classes
       ([class.prop]/9: an aggregate whose destructor is not
       user-provided, or a class with a trivial eligible constructor and a
       trivial, non-deleted destructor), arrays, and their cv versions */
    /* (answered above) */
    case UnaryTraitKind::IsBitwiseCloneable:
        return false;
    case UnaryTraitKind::IsImplicitLifetime: {
        if (kind == Type::Kind::Array) {
            answer = true;
            break;
        }
        if (kind != Type::Kind::ClassType) {
            answer = !is_void && !reference && kind != Type::Kind::Function;
            break;
        }
        auto ask = [&](UnaryTraitKind k, bool &a) {
            return class_property_trait(static_cast<int>(k), t, a);
        };
        bool aggregate = false, destructor = false;
        if (!ask(UnaryTraitKind::IsAggregate, aggregate) ||
            !ask(UnaryTraitKind::IsTriviallyDestructible, destructor))
            return false;
        if (aggregate) {
            /* [dcl.fct.def.default]/5: user-provided is user-declared and
               not defaulted or deleted on its first declaration */
            EntityIndex c = type_table[t.unqualified()].entity;
            EntityIndex d = entity_table[c].details().destructor;
            answer = !d || entity_table[d].implicit || declared_defaulted(d) ||
                     declared_deleted(d);
            break;
        }
        if (!destructor)
            break;
        /* [class.prop]/9: a trivial eligible (not deleted) default, copy
           or move constructor */
        EntityIndex c = type_table[t.unqualified()].entity;
        bool trivial = false;
        for (GnuMember k :
             {GnuMember::DefaultConstructor, GnuMember::CopyConstructor,
              GnuMember::MoveConstructor}) {
            GnuMemberFacts facts;
            if (!gnu_special_member(c, k, facts))
                return false;
            if (facts.exists && !facts.deleted && facts.trivial)
                trivial = true;
        }
        answer = trivial;
        break;
    }
    /* [meta.unary.prop.query] rank: the number of dimensions */
    case UnaryTraitKind::ArrayRank:
        value = 0;
        while (type_table[t.unqualified()].kind == Type::Kind::Array) {
            t = type_table[t.unqualified()].operand;
            value++;
        }
        return true;
    }
    value = answer;
    return true;
}

/* [dcl.init]/17.6.2: the same class initialized from a value of
   category c: the copy or move constructor chosen, [over.match.ctor];
   a deleted one, or the implicit one deleted ([class.copy.ctor]/10), makes
   it ill-formed.  known is false for what is not analysed (constructor
   templates) */
bool SemanticAnalysis::copy_constructible_from(EntityIndex c,
                                               ValueCategory category,
                                               bool source_const, bool &known)
{
    CopySelection selected = select_copy_constructor(
        c, category != ValueCategory::Lvalue, source_const);
    if (!selected.known) {
        known = false;
        return false;
    }
    /* [over.ics.rank]/3.2.3: X(X&&) = default, trivial, is no entity: an
       rvalue that is not const binds to it in preference to a copy
       constructor (deleted or not), as trivial_copy_selected's */
    if (category != ValueCategory::Lvalue && !source_const &&
        entity_table[c].defaulted_move_constructor &&
        entity_table[c].details().defaulted_constructor_access ==
            Access::Public &&
        !(selected.constructor && selected.rvalue_reference))
        return true;
    /* [over.match]/4: a deleted function selected makes the
       initialization ill-formed; [class.access]/1: a private or protected
       one is no candidate the trait's context can use */
    if (selected.constructor)
        return !entity_table[selected.constructor].deleted &&
               entity_table[selected.constructor].access == Access::Public;
    /* X(const X&) = default, trivial: no entity, but declared, which a
       declared move constructor does not delete ([class.copy.ctor]/6) */
    if (entity_table[c].defaulted_copy_constructor)
        return !entity_table[c].implicit_copy_deleted;
    /* none declared binds: the implicit X(const X&), which a declared move
       constructor or assignment deletes ([class.copy.ctor]/6) */
    if (declares_move_constructor(c) || declares_copy_constructor(c))
        return false;
    return !entity_table[c].implicit_copy_deleted;
}

/* [meta.rel] is_convertible<From, To>: "the return expression in the
   following code would be well-formed": To test() { return
   declval<From>(); }.  "Both are void" is true; a void To or From
   otherwise, and a To that is an array, a function or an abstract class
   (no object to return), is false.  declval<From>() is From&&: an xvalue,
   a function's lvalue.  unknown when the analysis cannot tell. */
bool SemanticAnalysis::convertible_types(SyntaxRef n, QualifiedType from,
                                         QualifiedType to, bool &known)
{
    known = true;
    const struct Type f = type_table[from.unqualified()];
    const struct Type t = type_table[to.unqualified()];
    bool from_void = f.kind == Type::Kind::Fundamental &&
                     f.fundamental == FundamentalType::Void;
    bool to_void = t.kind == Type::Kind::Fundamental &&
                   t.fundamental == FundamentalType::Void;
    if (from_void || to_void)
        return from_void && to_void;
    if (t.kind == Type::Kind::Array || t.kind == Type::Kind::Function)
        return false;
    if (abstract_class(to))
        return false;
    ExpressionMeaning value;
    value.type = from;
    value.category = ValueCategory::Xvalue;
    if (f.kind == Type::Kind::Function)
        value.category = ValueCategory::Lvalue;
    /* a reference From: declval<From&>() is an lvalue, From&& an xvalue */
    if (f.kind == Type::Kind::LvalueReference ||
        f.kind == Type::Kind::RvalueReference) {
        value.type = f.operand;
        value.category = ValueCategory::Lvalue;
        if (f.kind == Type::Kind::RvalueReference &&
            type_table[f.operand.unqualified()].kind != Type::Kind::Function)
            value.category = ValueCategory::Xvalue;
    }
    ConversionSequence s = implicit_conversion_sequence(value, to, true);
    if (s.kind == ConversionSequence::Form::Unknown)
        known = false;
    if (!known)
        return false;
    if (s.kind == ConversionSequence::Form::Bad || s.ambiguous)
        return false;
    /* [over.match]/4: a deleted function selected makes the
       initialization ill-formed; [class.access.base]/6: so does an
       inaccessible base ([conv.ptr]/3, [conv.mem]/2) */
    if (s.function && entity_table[s.function].deleted)
        return false;
    /* [meta.rel]/5: "Access checking is performed in a context unrelated
       to To and From": a converting function that is not public */
    if (s.function && entity_table[s.function].access != Access::Public)
        return false;
    if (s.base_from && s.base_to) {
        OwnedArray<EntityIndex> steps;
        if (nonvirtual_path(s.base_from, s.base_to, steps)) {
            for (uint32_t i = 0; i < steps.size(); i++)
                if (entity_table[steps[i]].access != Access::Public)
                    return false;
        }
    }
    /* [stmt.return]/3: the returned object's destructor is potentially
       invoked: a deleted or (in that unrelated context) non-public one
       makes the return ill-formed */
    if (t.kind == Type::Kind::ClassType) {
        EntityIndex d = entity_table[t.entity].details().destructor;
        if (d && (entity_table[d].deleted ||
                  entity_table[d].access != Access::Public))
            return false;
    }
    /* [dcl.init]/17.6.2: an object of the class or of a class derived from
       it is copied by the class's constructors */
    if (!s.function && t.kind == Type::Kind::ClassType &&
        type_table[value.type.unqualified()].kind == Type::Kind::ClassType &&
        same_or_derived_class(value, t.entity)) {
        /* [dcl.init]/17.6.2: copy-initialization from the class's own type
           considers all its constructors, [temp.mem]/1: the specializations
           of its constructor templates too, which a template taking the
           argument by forwarding reference can win over the copy
           constructor ([over.match.best]/2.5, [over.ics.rank]/3.2.3) */
        if (entity_table[t.entity].details().constructor_templates) {
            InitializedValue made;
            bool ok = false;
            AnalysisResult r =
                try_initialization(n, value, to, InitForm::Copy, made, ok);
            if (r != AnalysisResult::WellFormed)
                known = false;
            return ok;
        }
        return copy_constructible_from(t.entity, value.category,
                                       value.type.cv().has(cv_const), known);
    }
    return true;
}

/* [ext:clang_type_traits] a trait of a class's properties (from
   __is_abstract on in unary-traits.inc) needs the class complete, as
   [meta.unary.prop]'s preconditions say; clang makes an incomplete one an
   error, except where it answers without looking: __is_abstract,
   __is_polymorphic and __is_empty of a union, those and __is_aggregate
   and __is_final of an array, and the destructible traits of an array of
   unknown bound */
bool SemanticAnalysis::incomplete_class_trait(int which, QualifiedType t)
{
    auto kind = static_cast<UnaryTraitKind>(which);
    if (which < static_cast<int>(UnaryTraitKind::IsAbstract) ||
        kind == UnaryTraitKind::IsCompleteType)
        return false;
    bool looks_past_union = kind == UnaryTraitKind::IsAbstract ||
                            kind == UnaryTraitKind::IsPolymorphic ||
                            kind == UnaryTraitKind::IsEmpty;
    bool looks_past_array =
        looks_past_union || kind == UnaryTraitKind::IsImplicitLifetime ||
        kind == UnaryTraitKind::IsAggregate || kind == UnaryTraitKind::IsFinal;
    bool destructible = kind == UnaryTraitKind::IsTriviallyDestructible ||
                        kind == UnaryTraitKind::IsDestructible ||
                        kind == UnaryTraitKind::IsNothrowDestructible;
    const struct Type &outer = type_table[t.unqualified()];
    if (outer.kind == Type::Kind::Array) {
        if (looks_past_array)
            return false;
        if (destructible && !outer.bound_known)
            return false;
    }
    QualifiedType e = t;
    while (type_table[e.unqualified()].kind == Type::Kind::Array)
        e = type_table[e.unqualified()].operand;
    const struct Type &ek = type_table[e.unqualified()];
    if (ek.kind != Type::Kind::ClassType)
        return false;
    complete_for_trait(ek.entity);
    const auto &c = entity_table[ek.entity];
    if (c.defined || c.details().size)
        return false;
    if (c.union_ && looks_past_union)
        return false;
    /* (with -fms-extensions a class-head's sealed is not analysed yet: a
       class defined with it would look incomplete) */
    if (tokens.files.behavior.microsoft_extensions)
        return false;
    return true;
}

/* [impl.clang] the answers for an incomplete class that
   incomplete_class_trait lets through: an array of one is no empty,
   polymorphic, abstract or final class but an aggregate and of implicit
   lifetime, and T[] is not destructible; an incomplete union is never
   empty, polymorphic or abstract */
bool SemanticAnalysis::incomplete_class_answer(int which, QualifiedType t,
                                               int64_t &value)
{
    auto kind = static_cast<UnaryTraitKind>(which);
    /* only the traits below complete the class: another (__is_class of
       pair<T, U> with T incomplete) must not instantiate it,
       [temp.inst]/2 */
    switch (kind) {
    case UnaryTraitKind::IsEmpty:
    case UnaryTraitKind::IsPolymorphic:
    case UnaryTraitKind::IsAbstract:
    case UnaryTraitKind::IsFinal:
    case UnaryTraitKind::IsAggregate:
    case UnaryTraitKind::IsImplicitLifetime:
    case UnaryTraitKind::IsDestructible:
    case UnaryTraitKind::IsNothrowDestructible:
    case UnaryTraitKind::IsTriviallyDestructible:
        break;
    default:
        return false;
    }
    const struct Type &outer = type_table[t.unqualified()];
    QualifiedType e = t;
    while (type_table[e.unqualified()].kind == Type::Kind::Array)
        e = type_table[e.unqualified()].operand;
    const struct Type &ek = type_table[e.unqualified()];
    if (ek.kind != Type::Kind::ClassType ||
        entity_table[ek.entity].kind != Entity::Kind::ClassType)
        return false;
    bool destructible = kind == UnaryTraitKind::IsDestructible ||
                        kind == UnaryTraitKind::IsNothrowDestructible ||
                        kind == UnaryTraitKind::IsTriviallyDestructible;
    /* of an array the answer is the array's, whatever its element: the
       element class is not instantiated (clang's), unless T[N]'s
       destructibility asks for the element's */
    if (outer.kind != Type::Kind::Array || (destructible && outer.bound_known))
        complete_for_trait(ek.entity);
    const Entity &c = entity_table[ek.entity];
    if (outer.kind != Type::Kind::Array && (c.defined || c.details().size))
        return false;
    switch (kind) {
    case UnaryTraitKind::IsEmpty:
    case UnaryTraitKind::IsPolymorphic:
    case UnaryTraitKind::IsAbstract:
        if (outer.kind != Type::Kind::Array && !c.union_)
            return false;
        value = 0;
        return true;
    case UnaryTraitKind::IsFinal:
        if (outer.kind != Type::Kind::Array)
            return false;
        value = 0;
        return true;
    case UnaryTraitKind::IsAggregate:
    case UnaryTraitKind::IsImplicitLifetime:
        if (outer.kind != Type::Kind::Array)
            return false;
        value = 1;
        return true;
    case UnaryTraitKind::IsDestructible:
    case UnaryTraitKind::IsNothrowDestructible:
    case UnaryTraitKind::IsTriviallyDestructible:
        if (outer.kind != Type::Kind::Array || outer.bound_known)
            return false;
        value = 0;
        return true;
    default:
        return false;
    }
}

/* [ext:clang_type_traits] __builtin_lt_synthesizes_from_spaceship(T, U)
   (and le, gt, ge): whether declval<T>() < declval<U>(), as an unevaluated
   operand, chooses a candidate rewritten from an operator<=>
   ([over.match.oper]/3.4, /8); false where it is ill-formed or no
   operator function is chosen (the built-in operators) */
AnalysisResult SemanticAnalysis::clang_synthesizes_from_spaceship(
    SyntaxRef n, PreprocessingOpOrPunc op, ExpressionMeaning &m)
{
    VTRY_VALUE(t, type_id(first_element(n.elements(2))));
    VTRY_VALUE(u, type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(t) || depends_on_template_parameter(u))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "a synthesizes-from-spaceship trait of a dependent type");
    ExpressionMeaning left = declval_meaning(t);
    ExpressionMeaning right = declval_meaning(u);
    left.node =
        expression_node(SemanticNode::Kind::Constant, left, n.first_token());
    right.node =
        expression_node(SemanticNode::Kind::Constant, right, n.first_token());
    bool value = false;
    if (fundamental_of(left.type) != FundamentalType::Void &&
        fundamental_of(right.type) != FundamentalType::Void) {
        ExpressionMeaning result;
        bool handled = false;
        SubstitutionMark mark = mark_substitution();
        substituting++;
        unevaluated++;
        operator_from_three_way = false;
        AnalysisResult r = binary_operator_function(
            n, n.first_token(), op, SyntaxElement{}, left, SyntaxElement{},
            right, handled, result);
        unevaluated--;
        substituting--;
        if (r == AnalysisResult::IllFormed) {
            if (!undo_substitution(mark))
                return r;
        } else if (r != AnalysisResult::WellFormed) {
            return r;
        } else {
            value = handled && operator_from_three_way;
        }
    }
    m = integer_constant(FundamentalType::Bool, value, n.first_token());
    return AnalysisResult::WellFormed;
}

/* [ext:clang_type_traits] clang-type-trait-expression: a prvalue of type
   bool, a constant.  The traits analysis answers so far:
     __is_convertible(From, To) (and __is_convertible_to): [meta.rel]
     is_convertible, by convertible_types;
     __is_same(T, U) (GCC's spelling __is_same_as): [meta.rel] is_same,
     "T and U name the same type with the same cv-qualifications";
     unary-traits.inc's traits of one type, by its category.
   A template's own operands are dependent: the template is analysed with
   its arguments when instantiated, as sizeof's operand is */
AnalysisResult SemanticAnalysis::clang_type_trait(SyntaxRef n,
                                                  ExpressionMeaning &m)
{
    OwnedBuffer written;
    tokens.spelling(first_element(n.elements()).token(), written.get());
    const char *name = written.data();
    bool same = trait_spelled(name, written.size(), "__is_same") ||
                trait_spelled(name, written.size(), "__is_same_as");
    bool convertible =
        trait_spelled(name, written.size(), "__is_convertible") ||
        trait_spelled(name, written.size(), "__is_convertible_to");
    /* [meta.rel] is_nothrow_convertible: convertible, and the conversion
       does not throw (a scalar's never does) */
    bool nothrow_convertible =
        trait_spelled(name, written.size(), "__is_nothrow_convertible");
    convertible = convertible || nothrow_convertible;
    struct SpaceshipTrait {
        const char *name;
        PreprocessingOpOrPunc op;
    };
    static constexpr auto spaceship_traits = std::to_array<SpaceshipTrait>({
        {.name = "__builtin_lt_synthesizes_from_spaceship",
         .op = PreprocessingOpOrPunc::Less},
        {.name = "__builtin_le_synthesizes_from_spaceship",
         .op = PreprocessingOpOrPunc::LessEqual},
        {.name = "__builtin_gt_synthesizes_from_spaceship",
         .op = PreprocessingOpOrPunc::Greater},
        {.name = "__builtin_ge_synthesizes_from_spaceship",
         .op = PreprocessingOpOrPunc::GreaterEqual},
    });
    for (const SpaceshipTrait &trait : spaceship_traits) {
        if (!trait_spelled(name, written.size(), trait.name))
            continue;
        if (n.size() == 6 &&
            first_element(n.elements(2)).is(SyntaxKind::TypeId) &&
            first_element(n.elements(4)).is(SyntaxKind::TypeId))
            return clang_synthesizes_from_spaceship(n, trait.op, m);
        return ill_formed(n, "the trait takes two types", "ext.clang");
    }
    if (trait_spelled(name, written.size(), "__is_constructible"))
        return clang_constructible_trait(n, false, false, m);
    if (trait_spelled(name, written.size(), "__is_nothrow_constructible"))
        return clang_constructible_trait(n, true, false, m);
    if (trait_spelled(name, written.size(), "__is_trivially_constructible"))
        return clang_constructible_trait(n, false, true, m);
    if (n.size() == 6 && first_element(n.elements(2)).is(SyntaxKind::TypeId) &&
        first_element(n.elements(4)).is(SyntaxKind::TypeId)) {
        if (trait_spelled(name, written.size(), "__is_base_of"))
            return clang_base_of_trait(n, false, m);
        if (trait_spelled(name, written.size(),
                          "__is_pointer_interconvertible_base_of"))
            return clang_base_of_trait(n, false, m, true);
        if (trait_spelled(name, written.size(), "__is_layout_compatible"))
            return clang_layout_compatible_trait(n, m);
        if (trait_spelled(name, written.size(), "__builtin_is_virtual_base_of"))
            return clang_base_of_trait(n, true, m);
        if (trait_spelled(name, written.size(),
                          "__reference_binds_to_temporary") ||
            trait_spelled(name, written.size(),
                          "__reference_constructs_from_temporary"))
            return clang_reference_temporary_trait(n, 0, m);
        if (trait_spelled(name, written.size(),
                          "__reference_converts_from_temporary"))
            return clang_reference_temporary_trait(n, 2, m);
        if (trait_spelled(name, written.size(), "__is_assignable"))
            return clang_assignable_trait(n, 0, m);
        if (trait_spelled(name, written.size(), "__is_nothrow_assignable"))
            return clang_assignable_trait(n, 1, m);
        if (trait_spelled(name, written.size(), "__is_trivially_assignable"))
            return clang_assignable_trait(n, 2, m);
    }
    /* [meta.unary.prop.query] extent: __array_extent(T, N), the number of
       elements of the Nth dimension of the array type T (0: none, a
       dimension of unknown bound or no array) as a size_t */
    if (n.size() == 6 &&
        trait_spelled(name, written.size(), "__array_extent") &&
        first_element(n.elements(2)).is(SyntaxKind::TypeId) &&
        !first_element(n.elements(4)).is(SyntaxKind::TypeId)) {
        VTRY_VALUE(t, type_id(first_element(n.elements(2))));
        if (depends_on_template_parameter(t) ||
            names_dependent_entity(first_element(n.elements(4)).first_token(),
                                   first_element(n.elements(4)).end_token()))
            return not_supported_because(
                n, "temp.dep.constexpr",
                "__array_extent with a dependent type or dimension");
        ExpressionMeaning index;
        VTRY(r, expression(first_element(n.elements(4)), index));
        VTRY_SET(r, operand_value(n, index));
        bool constant = false;
        if (is_integral(index.type))
            VTRY_SET(r, integral_constant_expression(n, index, constant));
        if (!constant)
            return not_supported_because(n, "ext.clang",
                                         "__array_extent with a dimension that "
                                         "is not an integral constant");
        common::Int128 dimension = integer_value(
            tokens.files.behavior, fundamental_of(index.type), index.value);
        if (dimension < 0)
            return not_supported_because(
                n, "ext.clang", "__array_extent with a negative dimension");
        uint64_t extent = 0;
        QualifiedType k = t;
        for (common::Int128 i = 0;; i++) {
            const struct Type &at = type_table[k.unqualified()];
            if (at.kind != Type::Kind::Array)
                break;
            if (i == dimension) {
                if (at.bound_known)
                    extent = at.bound;
                break;
            }
            k = at.operand;
        }
        m = integer_constant(FundamentalType::UnsignedLongInt, extent,
                             n.first_token());
        return AnalysisResult::WellFormed;
    }
    /* [ext:clang_type_traits] __is_lvalue_expr(expression) and
       __is_rvalue_expr(expression): the expression's value category
       ([basic.lval]); clang's rvalue is a prvalue, so an xvalue is
       neither */
    bool lvalue_trait = trait_spelled(name, written.size(), "__is_lvalue_expr");
    if ((lvalue_trait ||
         trait_spelled(name, written.size(), "__is_rvalue_expr")) &&
        n.size() == 4 && !first_element(n.elements(2)).is(SyntaxKind::TypeId)) {
        if (names_dependent_entity(first_element(n.elements(2)).first_token(),
                                   first_element(n.elements(2)).end_token()))
            return not_supported_because(n, "temp.dep.constexpr",
                                         "__is_lvalue_expr or __is_rvalue_expr "
                                         "of a dependent expression");
        ExpressionMeaning operand;
        unevaluated++;
        AnalysisResult r = expression(first_element(n.elements(2)), operand);
        unevaluated--;
        if (r != AnalysisResult::WellFormed)
            return r;
        bool answer = operand.category == ValueCategory::Prvalue;
        if (lvalue_trait)
            answer = operand.category == ValueCategory::Lvalue;
        m = integer_constant(FundamentalType::Bool, answer, n.first_token());
        return AnalysisResult::WellFormed;
    }
    /* [ext:clang_type_traits] __can_pass_in_regs(T): of an unqualified
       complete class type, whether it is passed in registers ([abi:calls]:
       not non-trivial for the purposes of calls); anything else is
       ill-formed */
    if (trait_spelled(name, written.size(), "__can_pass_in_regs")) {
        if (n.size() != 4 ||
            !first_element(n.elements(2)).is(SyntaxKind::TypeId))
            return ill_formed(n, "the trait takes one type", "ext.clang");
        VTRY_VALUE(t, type_id(first_element(n.elements(2))));
        if (depends_on_template_parameter(t))
            return not_supported_because(
                n, "temp.dep.constexpr",
                "__can_pass_in_regs of a dependent type");
        const struct Type &k = type_table[t.unqualified()];
        if (k.kind != Type::Kind::ClassType || t.cv())
            return ill_formed(n,
                              "__can_pass_in_regs of a type that is not an "
                              "unqualified class type",
                              "ext.clang");
        complete_for_trait(k.entity);
        if (!entity_table[k.entity].defined &&
            !entity_table[k.entity].details().size)
            return ill_formed(n, "a type trait of an incomplete class",
                              "ext.clang");
        m = integer_constant(FundamentalType::Bool,
                             passes_in_registers(k.entity), n.first_token());
        return AnalysisResult::WellFormed;
    }
    /* ( type-id ): a trait of the type's category */
    if (!same && !convertible && n.size() == 4 &&
        first_element(n.elements(2)).is(SyntaxKind::TypeId)) {
        int which = unary_trait_named(name, written.size());
        if (which < 0)
            return not_supported_because(
                n, "ext.clang",
                "a type trait of one type with an unknown name");
        VTRY_VALUE(t, trait_type_id(first_element(n.elements(2))));
        if (depends_on_template_parameter(t))
            return not_supported_because(
                n, "temp.dep.constexpr",
                "a unary type trait of a dependent type");
        /* [impl.clang] a variable length array: an error for the traits of
           its bound and of implicit-lifetime types, not a literal type or
           trivially relocatable ("a variably-modified type"), and otherwise
           the answer for an array of the same element type with a bound */
        if (variable_length_array(t)) {
            auto kind = static_cast<UnaryTraitKind>(which);
            if (kind == UnaryTraitKind::IsBoundedArray ||
                kind == UnaryTraitKind::IsUnboundedArray ||
                kind == UnaryTraitKind::IsImplicitLifetime)
                return ill_formed(n,
                                  "variable length arrays are not supported "
                                  "in this type trait",
                                  "ext.clang");
            if (kind == UnaryTraitKind::IsLiteral ||
                kind == UnaryTraitKind::IsCppTriviallyRelocatable) {
                m = integer_constant(FundamentalType::Bool, 0, n.first_token());
                return AnalysisResult::WellFormed;
            }
            const struct Type &k = type_table[t.unqualified()];
            t = QualifiedType::make(type_table.array_of(k.operand, 1), t.cv());
        }
        if (incomplete_class_trait(which, t))
            return ill_formed(n, "a type trait of an incomplete class",
                              "ext.clang");
        int64_t value = 0;
        bool known = incomplete_class_answer(which, t, value);
        if (!known && !unary_trait(which, t, value))
            return not_supported_because(
                n, "ext.clang",
                "a unary type trait with no answer for this type");
        FundamentalType result = FundamentalType::Bool;
        if (which == static_cast<int>(UnaryTraitKind::ArrayRank))
            result = FundamentalType::UnsignedLongInt;
        m = integer_constant(result, static_cast<uint64_t>(value),
                             n.first_token());
        return AnalysisResult::WellFormed;
    }
    /* ( type-id , type-id ) */
    if ((!same && !convertible) || n.size() != 6 ||
        !first_element(n.elements(2)).is(SyntaxKind::TypeId) ||
        !first_element(n.elements(4)).is(SyntaxKind::TypeId))
        return not_supported_because(
            n, "ext.clang",
            "a type trait builtin with an unrecognized name or argument form");
    VTRY_VALUE(t, trait_type_id(first_element(n.elements(2))));
    VTRY_VALUE(u, trait_type_id(first_element(n.elements(4))));
    if (depends_on_template_parameter(t) || depends_on_template_parameter(u))
        return not_supported_because(n, "temp.dep.constexpr",
                                     "a binary type trait of dependent types");
    if (has_variable_bound(t) || has_variable_bound(u))
        return not_supported_because(
            n, "ext.clang", "a binary type trait of a variable length array");
    bool answer = t == u;
    if (convertible) {
        bool known = true;
        answer = convertible_types(n, t, u, known);
        if (!known)
            return not_supported_because(
                n, "over.best.ics",
                "a convertibility trait whose conversion could not be decided");
        /* [meta.rel] is_nothrow_convertible: the copy-initialization
           To to = declval<From>() is "known not to throw any exceptions":
           the constructor or conversion function it calls, and what that
           calls, are analysed for it ([except.spec]) */
        if (nothrow_convertible && answer &&
            (class_or_referenced_class(t) || class_or_referenced_class(u))) {
            ExpressionMeaning value = declval_meaning(t);
            value.node = expression_node(SemanticNode::Kind::Constant, value,
                                         n.first_token());
            InitializedValue made;
            bool ok = false;
            VTRY(r_init,
                 try_initialization(n, value, u, InitForm::Copy, made, ok));
            if (!ok)
                return not_supported_because(
                    n, "over.best.ics",
                    "a nothrow-convertibility trait whose initialization "
                    "analysis does not form");
            bool throwing = false;
            VTRY(r_throw, potentially_throwing(n, made.node, throwing));
            const struct Type &to = type_table[u.unqualified()];
            if (!throwing && to.kind == Type::Kind::ClassType) {
                /* [impl.clang] the converted object is destroyed in the
                   expression clang asks about: a destructor that may throw
                   makes it false */
                bool throws = false;
                if (class_destructible(to.entity, throws) && throws)
                    throwing = true;
                /* [dcl.init]/17.6.3 before C++17: a source of another
                   class is converted to a temporary of To, which To's
                   copy or move constructor then initializes the object
                   from (P0135R1 made it the result object) */
                const struct Type &from =
                    type_table[referenced_type(t).unqualified()];
                bool same_class = from.kind == Type::Kind::ClassType &&
                                  same_or_derived_class(value, to.entity);
                if (!throwing && !same_class &&
                    !tokens.files.behavior.has(
                        LanguageFeature::GuaranteedCopyElision)) {
                    QualifiedType moved = QualifiedType::make(
                        type_table.rvalue_reference_to(
                            QualifiedType::make(u.unqualified(), cv_none)),
                        cv_none);
                    bool nothrow_move = false;
                    VTRY(r_move, constructible_types(n, u, {&moved, 1}, true,
                                                     nothrow_move));
                    if (!nothrow_move)
                        throwing = true;
                }
            }
            answer = !throwing;
        }
    }
    m = integer_constant(FundamentalType::Bool, answer, n.first_token());
    return AnalysisResult::WellFormed;
}

/* whether t, without a reference, is a class type */
bool SemanticAnalysis::class_or_referenced_class(QualifiedType t) const
{
    const struct Type *k = &type_table[t.unqualified()];
    if (k->kind == Type::Kind::LvalueReference ||
        k->kind == Type::Kind::RvalueReference)
        k = &type_table[k->operand.unqualified()];
    return k->kind == Type::Kind::ClassType;
}

/* [meta.trans.other] decay_t<T>: the type of a T passed by value */
QualifiedType SemanticAnalysis::decayed(QualifiedType t)
{
    const struct Type *k = &type_table[t.unqualified()];
    if (k->kind == Type::Kind::LvalueReference ||
        k->kind == Type::Kind::RvalueReference)
        t = k->operand;
    k = &type_table[t.unqualified()];
    if (k->kind == Type::Kind::Array)
        return QualifiedType::make(type_table.pointer_to(k->operand), cv_none);
    if (k->kind == Type::Kind::Function)
        return QualifiedType::make(type_table.pointer_to(t), cv_none);
    return QualifiedType::make(t.unqualified(), cv_none);
}

/*
 * [ext:clang_builtin_templates] (clang's BuiltinTemplates.td):
 *
 *     __builtin_common_type<Template, TypeIdentity, Empty, T...>
 *
 * is TypeIdentity<C> when the types T have the common type C of
 * [meta.trans.other]/3 (common_type's rules, the user's specializations
 * of it reached through Template<T1, T2>), Empty when they have none.
 * libc++'s common_type derives from it with
 * Template = __common_type_t (common_type<T...>::type) when __has_builtin
 * says it exists.  Template and TypeIdentity are written as names of
 * templates; T... may expand an instantiation's pack.
 */
bool SemanticAnalysis::is_builtin_common_type(uint32_t name) const
{
    static constexpr char spelled[] = "__builtin_common_type";
    return name == tokens.pp.identifier(spelled, sizeof spelled - 1) + 1;
}

/* a builtin template's template-arguments as written, each with whether
   it is a pack expansion */
AnalysisResult
SemanticAnalysis::builtin_template_arguments(SyntaxRef id,
                                             OwnedArray<SyntaxElement> &written,
                                             OwnedArray<bool> &expansion)
{
    OwnedArray<SyntaxElement> angled;
    between_angles(id, angled);
    for (SyntaxElement part : angled) {
        if (part.is(PreprocessingOpOrPunc::Ellipsis)) {
            if (written.empty() || expansion.back())
                return not_supported_because(id, "temp.variadic",
                                             "a builtin template argument list "
                                             "with a misplaced ellipsis");
            expansion.back() = true;
            continue;
        }
        if (part.is(SyntaxKind::TemplateArgumentList)) {
            if (!expansion_list(part, written, expansion))
                return not_supported_because(
                    id, "temp.variadic",
                    "a builtin template argument list whose pack expansion "
                    "could not be listed");
        } else {
            written.append(part);
            expansion.append(false);
        }
    }
    for (size_t w = 0; w < written.size(); w++)
        if (written[w].is(SyntaxKind::TypeId) && written[w].size() == 2 &&
            last_element(written[w].elements())
                .is(PreprocessingOpOrPunc::Ellipsis))
            expansion[w] = true;
    return AnalysisResult::WellFormed;
}

/* the types of the template-arguments written[from ...), a pack
   expansion's once per element; dependent when one is, or when it expands
   a template's own pack not bound to elements */
AnalysisResult SemanticAnalysis::builtin_template_types(
    SyntaxRef id, const OwnedArray<SyntaxElement> &written,
    const OwnedArray<bool> &expansion, size_t from,
    OwnedArray<QualifiedType> &types, bool &dependent)
{
    for (size_t w = from; w < written.size(); w++) {
        SyntaxElement a = written[w];
        if (!a.is(SyntaxKind::TypeId))
            return not_supported_because(id, "ext.clang",
                                         "a builtin template argument that is "
                                         "not a type where types are expected");
        SyntaxElement dedup = {};
        if (expansion[w])
            dedup = dedup_pack_pattern(a);
        if (dedup) {
            VTRY(r, dedup_pack_types(dedup, types, dependent));
            continue;
        }
        uint32_t times = 1;
        if (expansion[w]) {
            TokenIndex first = first_token(a);
            TokenIndex end = a.end_token();
            if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                       PreprocessingOpOrPunc::Ellipsis))
                end--;
            /* a template's own pack, not bound to elements: a dependent
               template-id */
            if (!expansion_count(first, end, times)) {
                dependent = true;
                continue;
            }
        }
        for (uint32_t k = 0; k < times; k++) {
            QualifiedType t;
            AnalysisResult r = AnalysisResult::WellFormed;
            {
                ExpansionScope scope(*this, expansion[w], k, true);
                r = type_id(a).into(t);
            }
            if (r != AnalysisResult::WellFormed)
                return r;
            if (depends_on_template_parameter(t))
                dependent = true;
            types.append(t);
        }
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::builtin_common_type(SyntaxRef id,
                                                     TypeIndex &type)
{
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    VTRY(r, builtin_template_arguments(id, written, expansion));
    if (written.size() < 3 || expansion[0] || expansion[1] || expansion[2])
        return not_supported_because(
            id, "ext.clang",
            "__builtin_common_type with too few arguments or a pack among the "
            "first three");
    /* the two templates, by name */
    std::array<EntityIndex, 2> templates = {0, 0};
    for (uint32_t i = 0; i < 2; i++) {
        SyntaxElement a = written[i];
        TokenIndex first = first_token(a);
        TokenIndex end = first + 1;
        if (!a.is_token())
            end = a.end_token();
        if (end != first + 1 || tokens[first].kind != TokenKind::Identifier)
            return not_supported_because(
                id, "ext.clang",
                "__builtin_common_type with a template argument not written as "
                "a single name");
        LookupResult x =
            lookup_unqualified(tokens.identifier(first), LookupFilter::Any);
        EntityIndex e = x.entity;
        if (!e)
            e = x.unknown_entity;
        TemplateRef t = class_template_of(e);
        if (!t)
            t = alias_template_of(e);
        if (!t || function_templates[t].is_parameter ||
            function_templates[t].primary)
            return not_supported_because(
                id, "ext.clang",
                "__builtin_common_type with a name that is no usable class or "
                "alias template");
        templates[i] = e;
    }
    if (!written[2].is(SyntaxKind::TypeId))
        return not_supported_because(
            id, "ext.clang",
            "__builtin_common_type whose third argument is not a type");
    VTRY_VALUE(empty, type_id(written[2]));
    OwnedArray<QualifiedType> types;
    bool dependent = depends_on_template_parameter(empty);
    VTRY_SET(
        r, builtin_template_types(id, written, expansion, 3, types, dependent));
    if (dependent) {
        /* [temp.dep.type]/9: a template-id of dependent arguments */
        type = dependent_written_type(id);
        return AnalysisResult::WellFormed;
    }
    CommonFound found = CommonFound::None;
    QualifiedType c;
    VTRY_SET(r, common_type_of(id, templates[0], types.data(), types.size(),
                               found, c));
    if (found == CommonFound::None) {
        if (empty.cv())
            return not_supported_because(
                id, "ext.clang",
                "__builtin_common_type with no common type and a cv-qualified "
                "fallback type");
        type = empty.unqualified();
        return AnalysisResult::WellFormed;
    }
    return template_with_types(id, templates[1], &c, 1, type);
}

/*
 * [ext:clang_builtin_templates] __builtin_dedup_pack<T...> is a pack of the
 * types of T, each once (compared as canonical types, cv-qualifiers
 * included), in the order each is first written.  clang has it expanded at
 * once, in a template-argument-list or a base-specifier-list
 * ([temp.variadic]/5): its pattern there is the template-id itself.
 */
bool SemanticAnalysis::is_builtin_dedup_pack(uint32_t name) const
{
    static constexpr char spelled[] = "__builtin_dedup_pack";
    return name == tokens.pp.identifier(spelled, sizeof spelled - 1) + 1;
}

SyntaxElement SemanticAnalysis::dedup_pack_pattern(SyntaxElement x) const
{
    /* down the type-id (or base-specifier's name) to its template-id */
    while (!x.is_token() && !x.is(SyntaxKind::SimpleTemplateId)) {
        if (x.is(SyntaxKind::BaseSpecifier))
            x = last_element(x.elements());
        else if (x.size() == 1 ||
                 (x.size() == 2 && last_element(x.elements())
                                       .is(PreprocessingOpOrPunc::Ellipsis)))
            x = first_element(x.elements());
        else
            return {};
    }
    if (x.is_token())
        return {};
    SyntaxElement name = x.simple_template_id().template_name();
    if (!name || !is_builtin_dedup_pack(tokens.identifier(name.token())))
        return {};
    return x;
}

AnalysisResult SemanticAnalysis::dedup_pack_types(
    SyntaxRef id, OwnedArray<QualifiedType> &types, bool &dependent)
{
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    VTRY(listed, builtin_template_arguments(id, written, expansion));
    OwnedArray<QualifiedType> all;
    bool depends = false;
    VTRY(r, builtin_template_types(id, written, expansion, 0, all, depends));
    if (depends) {
        dependent = true;
        return AnalysisResult::WellFormed;
    }
    /* (types may hold another expansion's elements: each of these once
       among themselves only) */
    size_t first = types.size();
    for (QualifiedType t : all) {
        bool seen = false;
        for (size_t i = first; i < types.size() && !seen; i++)
            seen = types[i] == t;
        if (!seen)
            types.append(t);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [ext:clang_builtin_templates] __type_pack_element<N, T...> is the N-th
 * type of T (from 0); N an integral constant expression, less than
 * sizeof...(T), else ill-formed (clang's errors).  libc++'s tuple_element
 * and __type_list use it.
 */
bool SemanticAnalysis::is_builtin_type_pack_element(uint32_t name) const
{
    static constexpr char spelled[] = "__type_pack_element";
    return name == tokens.pp.identifier(spelled, sizeof spelled - 1) + 1;
}

AnalysisResult
SemanticAnalysis::builtin_type_pack_element(SyntaxRef id, TypeIndex &type,
                                            Optional<Qualifiers &> cv)
{
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    VTRY(r, builtin_template_arguments(id, written, expansion));
    if (written.empty() || expansion[0] || written[0].is(SyntaxKind::TypeId))
        return not_supported_because(id, "ext.clang",
                                     "__type_pack_element with no index or an "
                                     "index that is a pack or a type");
    OwnedArray<QualifiedType> types;
    bool dependent = false;
    VTRY_SET(
        r, builtin_template_types(id, written, expansion, 1, types, dependent));
    /* N: value-dependent when it names a template's own parameter
       ([temp.dep.constexpr]/2) */
    SyntaxElement n = written[0];
    TokenIndex first = first_token(n);
    TokenIndex end = first + 1;
    if (!n.is_token())
        end = n.end_token();
    if (dependent || names_dependent_entity(first, end)) {
        /* [temp.dep.type]/9: a template-id of dependent arguments */
        type = dependent_written_type(id);
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    r = expression(n, m);
    if (r != AnalysisResult::WellFormed)
        return r;
    VTRY_SET(r, operand_value(id, m));
    bool constant = false;
    if (is_integral(m.type)) {
        VTRY_SET(r, converted_constant_expression(
                        id, m, FundamentalType::UnsignedLongInt, constant));
    }
    if (!constant)
        return ill_formed(id,
                          "the index of __type_pack_element is an integral "
                          "constant expression",
                          "ext.clang");
    if (m.value >= types.size())
        return ill_formed(id,
                          "the index of __type_pack_element is less than the "
                          "number of types",
                          "ext.clang");
    /* a cv-qualified type to a caller that takes its cv (as an alias
       template's specialization); the others refuse it rather than drop
       the cv */
    if (types[m.value].cv() && !cv)
        return not_supported_because(
            id, "ext.clang",
            "__type_pack_element selecting a cv-qualified type in this "
            "context");
    if (cv)
        cv.value() = types[m.value].cv();
    type = types[m.value].unqualified();
    return AnalysisResult::WellFormed;
}

/*
 * [ext:clang_builtin_templates] __make_integer_seq<B, T, N> is
 * B<T, 0, 1, ..., N - 1>; N a converted constant expression of type T, not
 * negative (clang's errors).  libc++'s make_integer_sequence uses it.
 */
bool SemanticAnalysis::is_builtin_make_integer_seq(uint32_t name) const
{
    static constexpr char spelled[] = "__make_integer_seq";
    return name == tokens.pp.identifier(spelled, sizeof spelled - 1) + 1;
}

AnalysisResult SemanticAnalysis::builtin_make_integer_seq(SyntaxRef id,
                                                          TypeIndex &type)
{
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    VTRY(r, builtin_template_arguments(id, written, expansion));
    if (written.size() != 3 || expansion[0] || expansion[1] || expansion[2] ||
        written[2].is(SyntaxKind::TypeId))
        return not_supported_because(id, "ext.clang",
                                     "__make_integer_seq without a template, "
                                     "an element type and a length");
    /* B, by name */
    TokenIndex first = first_token(written[0]);
    if ((!written[0].is_token() && written[0].end_token() != first + 1) ||
        tokens[first].kind != TokenKind::Identifier)
        return not_supported_because(id, "ext.clang",
                                     "__make_integer_seq with a template "
                                     "argument not written as a single name");
    LookupResult x =
        lookup_unqualified(tokens.identifier(first), LookupFilter::Any);
    EntityIndex b = x.entity;
    if (!b)
        b = x.unknown_entity;
    TemplateRef t = class_template_of(b);
    if (!t)
        t = alias_template_of(b);
    if (!t)
        return not_supported_because(id, "ext.clang",
                                     "__make_integer_seq with a name that is "
                                     "no class or alias template");
    if (!written[1].is(SyntaxKind::TypeId))
        return not_supported_because(
            id, "ext.clang",
            "__make_integer_seq whose element type argument is not a type");
    VTRY_VALUE(element, type_id(written[1]));
    /* N: value-dependent when it names a template's own parameter
       ([temp.dep.constexpr]/2) */
    SyntaxElement n = written[2];
    TokenIndex end = first_token(n) + 1;
    if (!n.is_token())
        end = n.end_token();
    if (function_templates[t].is_parameter ||
        depends_on_template_parameter(element) ||
        names_dependent_entity(first_token(n), end)) {
        /* [temp.dep.type]/9: a template-id of dependent arguments.  For
           the mangler, when only the length depends and it is a non-type
           template parameter's name: the template (element 0), the
           element type (1) and the parameter's position (2) */
        EntityIndex length = 0;
        if (end == first_token(n) + 1 &&
            tokens[first_token(n)].kind == TokenKind::Identifier) {
            LookupResult named = lookup_unqualified(
                tokens.identifier(first_token(n)), LookupFilter::Any);
            length = named.entity;
            if (!length && !named.ambiguous)
                length = named.unknown_entity;
        }
        OwnedArray<WrittenBinding> parts;
        if (!function_templates[t].is_parameter &&
            !depends_on_template_parameter(element) && length &&
            entity_table[length].kind == Entity::Kind::None) {
            WrittenBinding part;
            SyntaxRef whole = id;
            part.cast = whole.index().index();
            part.element = 0;
            part.specialization = function_templates[t].entity;
            parts.append(part);
            part.specialization = 0;
            part.element = 1;
            part.type = element;
            parts.append(part);
            part.type = QualifiedType();
            part.element = 2;
            part.pack_position =
                static_cast<uint32_t>(entity_table[length].value) + 1;
            parts.append(part);
        }
        type = dependent_written_type(id, false, parts);
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    r = expression(n, m);
    if (r != AnalysisResult::WellFormed)
        return r;
    VTRY_SET(r, operand_value(id, m));
    bool constant = false;
    FundamentalType f = fundamental_of(element);
    if (!element.cv() && is_integral(element) && is_integral(m.type)) {
        VTRY_SET(r, converted_constant_expression(id, m, f, constant));
    }
    if (!constant)
        return ill_formed(id,
                          "the length of __make_integer_seq is an integral "
                          "constant expression of its type",
                          "ext.clang");
    if (fundamental_type_is_signed(tokens.files.behavior, f) &&
        static_cast<int64_t>(m.value) < 0)
        return ill_formed(id,
                          "the length of __make_integer_seq is not negative",
                          "ext.clang");
    const FunctionTemplate ft = function_templates[t];
    /* [temp.arg]/1: the template is given the type and m.value values;
       one with a single parameter that is no pack takes no value */
    if (ft.parameter_count == 1 &&
        !template_parameter_is_pack(ft.first_parameter) && m.value)
        return ill_formed(id,
                          "there shall be no more template-arguments than "
                          "there are template-parameters unless one of the "
                          "template-parameters declares a template parameter "
                          "pack",
                          "temp.arg");
    if (ft.parameter_count != 2 ||
        !template_parameter_is_pack(ft.first_parameter + 1))
        return not_supported_because(id, "ext.clang",
                                     "__make_integer_seq with a template not "
                                     "taking a type and a value pack");
    OwnedArray<TemplateArgument> arguments, values;
    TemplateArgument a;
    a.type = element;
    arguments.append(a);
    a.kind = TemplateArgument::KindT::Value;
    for (uint64_t i = 0; i < m.value; i++) {
        a.value = i;
        values.append(a);
    }
    arguments.append(make_pack({values.data(), values.size()}));
    if (ft.is_alias)
        return alias_template_specialization(id, t, arguments, type);
    EntityIndex c = 0;
    VTRY_SET(r,
             instantiate_class(id, t, arguments.data(), arguments.size(), c));
    type = entity_table[c].type.unqualified();
    return AnalysisResult::WellFormed;
}

/* [meta.trans.other]/3: the common type of count types */
AnalysisResult SemanticAnalysis::common_type_of(SyntaxRef id, EntityIndex base,
                                                const QualifiedType *types,
                                                uint32_t count,
                                                CommonFound &found,
                                                QualifiedType &out)
{
    found = CommonFound::None;
    /* /3.1: "If sizeof...(T) is zero, there shall be no member type." */
    if (!count)
        return AnalysisResult::WellFormed;
    /* /3.2: "If sizeof...(T) is one, ... common_type_t<T0, T0>" */
    if (count == 1) {
        QualifiedType two[2] = {types[0], types[0]};
        TypeIndex t = 0;
        SubstitutionMark mark = mark_substitution();
        substituting++;
        AnalysisResult r = template_with_types(id, base, two, 2, t);
        substituting--;
        if (r == AnalysisResult::IllFormed && undo_substitution(mark))
            return AnalysisResult::WellFormed;
        if (r != AnalysisResult::WellFormed)
            return r;
        found = CommonFound::Found;
        out = QualifiedType::make(t, cv_none);
        return AnalysisResult::WellFormed;
    }
    /* /3.4: "If sizeof...(T) is greater than two, ... Let C denote the
       same type, if any, as common_type_t<T1, T2>. If there is such a
       type C, the member typedef-name type shall denote the same type, if
       any, as common_type_t<C, R...>." (each through Template, which
       reaches the user's specializations) */
    QualifiedType c = types[0];
    for (uint32_t i = 1; i < count; i++) {
        QualifiedType two[2] = {c, types[i]};
        if (count == 2)
            return common_type_pair(id, base, two[0], two[1], found, out);
        TypeIndex t = 0;
        {
            SubstitutionMark mark = mark_substitution();
            substituting++;
            AnalysisResult r = template_with_types(id, base, two, 2, t);
            substituting--;
            if (r == AnalysisResult::IllFormed && undo_substitution(mark))
                return AnalysisResult::WellFormed;
            if (r != AnalysisResult::WellFormed)
                return r;
        }
        c = QualifiedType::make(t, cv_none);
    }
    found = CommonFound::Found;
    out = c;
    return AnalysisResult::WellFormed;
}

/* [meta.trans.other]/3.3: the common type of two types */
AnalysisResult
SemanticAnalysis::common_type_pair(SyntaxRef id, EntityIndex base,
                                   QualifiedType a, QualifiedType b,
                                   CommonFound &found, QualifiedType &out)
{
    found = CommonFound::None;
    QualifiedType d1 = decayed(a), d2 = decayed(b);
    /* /3.3.1: "If is_same_v<T1, D1> is false or is_same_v<T2, D2> is
       false, let C denote the same type, if any, as
       common_type_t<D1, D2>." */
    if (!(d1 == a) || !(d2 == b)) {
        std::array<QualifiedType, 2> two = {d1, d2};
        TypeIndex t = 0;
        SubstitutionMark mark = mark_substitution();
        substituting++;
        AnalysisResult r = template_with_types(id, base, two.data(), 2, t);
        substituting--;
        if (r == AnalysisResult::IllFormed && undo_substitution(mark))
            return AnalysisResult::WellFormed;
        if (r != AnalysisResult::WellFormed)
            return r;
        found = CommonFound::Found;
        out = QualifiedType::make(t, cv_none);
        return AnalysisResult::WellFormed;
    }
    /* /3.3.3: "if decay_t<decltype(false ? declval<D1>() :
       declval<D2>())> denotes a valid type, let C denote that type" */
    QualifiedType c;
    AnalysisResult r = common_conditional(id, d1, d2, found, c);
    if (r != AnalysisResult::WellFormed || found == CommonFound::Found) {
        out = decayed(c);
        return r;
    }
    /* /3.3.4: "if COND-RES(CREF(D1), CREF(D2)) denotes a type, let C
       denote the type decay_t<COND-RES(CREF(D1), CREF(D2))>" (C++20) */
    if (tokens.files.behavior.edition < StandardEdition::Cplusplus20)
        return AnalysisResult::WellFormed;
    QualifiedType r1 =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                d1.unqualified(), d1.cv() | cv_const)),
                            cv_none);
    QualifiedType r2 =
        QualifiedType::make(type_table.lvalue_reference_to(QualifiedType::make(
                                d2.unqualified(), d2.cv() | cv_const)),
                            cv_none);
    r = common_conditional(id, r1, r2, found, c);
    if (r == AnalysisResult::WellFormed && found == CommonFound::Found)
        out = decayed(c);
    return r;
}

/* declval<T>(): add_rvalue_reference_t<T>'s call, an lvalue of a function
   or of what an lvalue reference refers to, an xvalue of an object type, a
   prvalue of void */
ExpressionMeaning SemanticAnalysis::declval_meaning(QualifiedType given)
{
    QualifiedType t = given;
    const struct Type &k = type_table[t.unqualified()];
    ValueCategory c = ValueCategory::Xvalue;
    if (k.kind == Type::Kind::LvalueReference) {
        t = k.operand;
        c = ValueCategory::Lvalue;
    } else if (k.kind == Type::Kind::RvalueReference) {
        t = k.operand;
    }
    if (type_table[t.unqualified()].kind == Type::Kind::Function)
        c = ValueCategory::Lvalue;
    if (fundamental_of(t) == FundamentalType::Void)
        c = ValueCategory::Prvalue;
    ExpressionMeaning e;
    e.type = t;
    e.category = c;
    e.evaluation = Constness::NotConstant;
    return e;
}

/* decltype(false ? declval<A>() : declval<B>()), if it is a type */
AnalysisResult SemanticAnalysis::common_conditional(SyntaxRef id,
                                                    QualifiedType a,
                                                    QualifiedType b,
                                                    CommonFound &found,
                                                    QualifiedType &out)
{
    found = CommonFound::None;
    std::array<ExpressionMeaning, 2> e = {declval_meaning(a),
                                          declval_meaning(b)};
    /* [expr.cond]/2: both void: void; one: ill-formed (no throw) */
    bool v0 = fundamental_of(e[0].type) == FundamentalType::Void;
    bool v1 = fundamental_of(e[1].type) == FundamentalType::Void;
    if (v0 || v1) {
        if (v0 && v1) {
            found = CommonFound::Found;
            out = QualifiedType::make(e[0].type.unqualified(), cv_none);
        }
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning condition;
    condition.type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Bool), cv_none);
    condition.evaluation = Constness::Constant;
    ExpressionMeaning m;
    SubstitutionMark mark = mark_substitution();
    substituting++;
    unevaluated++;
    AnalysisResult r = conditional_operands(id, condition, e[0], e[1], m);
    unevaluated--;
    substituting--;
    if (r == AnalysisResult::IllFormed && undo_substitution(mark))
        return AnalysisResult::WellFormed;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [dcl.type.decltype]/1.3-1.5 */
    found = CommonFound::Found;
    out = m.type;
    if (m.category == ValueCategory::Lvalue)
        out = QualifiedType::make(type_table.lvalue_reference_to(m.type),
                                  cv_none);
    else if (m.category == ValueCategory::Xvalue)
        out = QualifiedType::make(type_table.rvalue_reference_to(m.type),
                                  cv_none);
    return AnalysisResult::WellFormed;
}

/* the type the template named (a class or alias template) denotes with
   type arguments, its last parameter a pack taking the rest */
AnalysisResult SemanticAnalysis::template_with_types(SyntaxRef id,
                                                     EntityIndex named,
                                                     const QualifiedType *types,
                                                     uint32_t count,
                                                     TypeIndex &type)
{
    TemplateRef t = class_template_of(named);
    bool alias = false;
    if (!t) {
        t = alias_template_of(named);
        alias = true;
    }
    const FunctionTemplate ft = function_templates[t];
    uint32_t parameters = ft.parameter_count;
    bool pack = parameters &&
                template_parameter_is_pack(ft.first_parameter + parameters - 1);
    uint32_t fixed = parameters;
    if (pack)
        fixed--;
    if (count < fixed || (!pack && count != fixed))
        return not_supported_because(id, "ext.clang",
                                     "a builtin template result whose argument "
                                     "count the template does not take");
    OwnedArray<TemplateArgument> arguments;
    for (uint32_t i = 0; i < fixed; i++) {
        if (entity_table[template_parameter_entities[ft.first_parameter + i]]
                .kind != Entity::Kind::TypedefName)
            return not_supported_because(id, "ext.clang",
                                         "a builtin template result for a "
                                         "template with a non-type parameter");
        TemplateArgument a;
        a.type = types[i];
        arguments.append(a);
    }
    if (pack) {
        if (entity_table[template_parameter_entities[ft.first_parameter +
                                                     fixed]]
                .kind != Entity::Kind::TypedefName)
            return not_supported_because(
                id, "ext.clang",
                "a builtin template result for a template with a non-type "
                "parameter pack");
        OwnedArray<TemplateArgument> elements;
        for (uint32_t i = fixed; i < count; i++) {
            TemplateArgument a;
            a.type = types[i];
            elements.append(a);
        }
        arguments.append(make_pack({elements.data(), elements.size()}));
    }
    if (alias)
        return alias_template_specialization(id, t, arguments, type);
    EntityIndex c = 0;
    VTRY(r, instantiate_class(id, t, arguments.data(), arguments.size(), c));
    type = entity_table[c].type.unqualified();
    return AnalysisResult::WellFormed;
}

/*
 * [meta.trans.sign] make_signed / make_unsigned, as clang's __make_signed
 * and __make_unsigned: "If T names a (possibly cv-qualified) signed
 * [unsigned] integer type then the member typedef type names the type T;
 * otherwise, if T names a (possibly cv-qualified) unsigned [signed]
 * integer type then type names the corresponding signed [unsigned]
 * integer type, with the same cv-qualifiers as T; otherwise, type names
 * the signed [unsigned] integer type with smallest rank for which sizeof(T)
 * == sizeof(type), with the same cv-qualifiers as T."  "Mandates: T is an
 * integral or enumeration type other than cv bool."  (char's
 * corresponding types are signed char and unsigned char; the character
 * types and enumerations take the third rule.)
 */
AnalysisResult SemanticAnalysis::changed_signedness(SyntaxRef n,
                                                    QualifiedType t,
                                                    bool to_signed,
                                                    QualifiedType &type)
{
    static constexpr FundamentalType pairs[][2] = {
        {FundamentalType::SignedChar, FundamentalType::UnsignedChar},
        {FundamentalType::ShortInt, FundamentalType::UnsignedShortInt},
        {FundamentalType::Int, FundamentalType::UnsignedInt},
        {FundamentalType::LongInt, FundamentalType::UnsignedLongInt},
        {FundamentalType::LongLongInt, FundamentalType::UnsignedLongLongInt},
        {FundamentalType::Int128, FundamentalType::UnsignedInt128},
    };
    unsigned side = 1;
    if (to_signed)
        side = 0;
    const struct Type &k = type_table[t.unqualified()];
    FundamentalType f = FundamentalType::None;
    if (k.kind == Type::Kind::Fundamental)
        f = k.fundamental;
    if (f == FundamentalType::Char) {
        type =
            QualifiedType::make(type_table.fundamental(pairs[0][side]), t.cv());
        return AnalysisResult::WellFormed;
    }
    for (const auto &p : pairs)
        if (f == p[0] || f == p[1]) {
            type = QualifiedType::make(type_table.fundamental(p[side]), t.cv());
            return AnalysisResult::WellFormed;
        }
    bool by_size =
        k.kind == Type::Kind::Enumeration || f == FundamentalType::WcharT ||
        f == FundamentalType::Char8T || f == FundamentalType::Char16T ||
        f == FundamentalType::Char32T;
    if (!by_size) {
        /* (_BitInt(N): no rule here) */
        if (f == FundamentalType::BitPreciseInt ||
            f == FundamentalType::UnsignedBitPreciseInt)
            return not_supported_because(
                n, "ext.clang",
                "__make_signed or __make_unsigned of a _BitInt");
        return ill_formed(n,
                          "the operand of __make_signed and __make_unsigned "
                          "is an integral or enumeration type other than "
                          "bool",
                          "meta.trans.sign");
    }
    uint64_t size = size_of_type(QualifiedType::make(t.unqualified(), cv_none));
    if (!size)
        return not_supported_because(
            n, "ext.clang",
            "__make_signed or __make_unsigned of a type with no size");
    for (const auto &p : pairs)
        if (size_of_type(QualifiedType::make(type_table.fundamental(p[side]),
                                             cv_none)) == size) {
            type = QualifiedType::make(type_table.fundamental(p[side]), t.cv());
            return AnalysisResult::WellFormed;
        }
    return not_supported_because(n, "ext.clang",
                                 "__make_signed or __make_unsigned with no "
                                 "integer type of the same size");
}

} // namespace cplusplus
