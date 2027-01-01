/*
 * type.h: [basic.types] the semantic model's types (doc/PLAN-sema.md).
 *
 * A type is a fundamental type ([basic.fundamental]), a class, or a
 * compound type ([basic.compound]) interned in its storage: one record per
 * structurally distinct type, so two types are the same exactly when their
 * stored forms are (doc/PLAN-sema.md, "Types").  Of the compound types,
 * pointers so far.
 */
#pragma once

#include "declaration.h"
#include "iterator.h"

namespace cplusplus::sema
{

class Class;
class Enumeration;
class Template;

/* [basic.types]/1: the three forms a stored type has */
enum class TypeForm : uint8_t {
    /* [basic.fundamental]: `which` */
    Fundamental,
    /* [class.pre]/1: a class, by its declaration's index */
    Class,
    /* [dcl.enum]: an enumeration, by its declaration's index, `which` its
       underlying type (fixed, or found at its closing brace: a type of it
       is made only once that is known) */
    Enumeration,
    /* [basic.compound]/1: by its record's index in the storage's
       interned compound types */
    Compound,
};

/* [basic.type.qualifier]/1: the cv-qualifiers of a type, at the level
   they qualify: of `const int *` the pointee's, of `int *const` the
   pointer's */
/* (bit-fields: a StoredType keeps them in one byte of its padding) */
struct CvQualifiers {
    bool const_ : 1 = false;
    bool volatile_ : 1 = false;
    /* [ext:gnu_restrict] __restrict, a qualifier of a pointer: part of its
       type, dropped with the others from a parameter's ([dcl.fct]/5) */
    bool restrict_ : 1 = false;
    /* [ext:microsoft_unaligned] __unaligned: part of the type, converted to
       and from as if it were not; its objects are of alignment 1 */
    bool unaligned_ : 1 = false;
    /* [ext:clang_address_space] address_space(N) as N + 1; 0: none (what
       address_space(0) names is not that) */
    uint8_t space : 4 = 0;
    static constexpr uint32_t spaces = 14;
    /* [ext:microsoft_calling_convention] ... what a pointer declared
       __ptr32, of 4 bytes, points to, where there is one
       (Storage::narrow_pointers): another space as in clang, instead of
       address_space(14) */
    static constexpr uint8_t narrow = spaces + 1;
    constexpr bool any() const
    {
        return const_ || volatile_ || restrict_ || unaligned_ || space;
    }
    /* [conv.qual]/3, [dcl.init.ref]/4: what these qualify is, by adding
       qualifiers, what `more` do: no address space is another's */
    constexpr bool within(CvQualifiers more) const
    {
        return (!const_ || more.const_) && (!volatile_ || more.volatile_) &&
               space == more.space;
    }
    /* [basic.type.qualifier]/1: both sets together (a cv-qualifier added
       twice through a typedef-name is one: [dcl.type.cv]/1) */
    constexpr CvQualifiers operator|(CvQualifiers other) const
    {
        return {.const_ = const_ || other.const_,
                .volatile_ = volatile_ || other.volatile_,
                .restrict_ = restrict_ || other.restrict_,
                .unaligned_ = unaligned_ || other.unaligned_,
                .space = common_space(other)};
    }
    /* [temp.deduct.type]: the address space `taken`, a parameter's
       qualifiers, leaves T */
    constexpr uint8_t left_space(CvQualifiers taken) const
    {
        if (taken.space)
            return 0;
        return space;
    }
    /* (of both sets: the one a set has) */
    constexpr uint8_t common_space(CvQualifiers other) const
    {
        if (space)
            return space;
        return other.space;
    }
    friend constexpr bool operator==(CvQualifiers, CvQualifiers) = default;
};

/* the qualifiers as clang names them in a message ("const volatile
   __restrict") */
constexpr const char *cv_spelling(CvQualifiers cv)
{
    constexpr std::array<const char *, 16> spellings = {
        "",
        "const",
        "volatile",
        "const volatile",
        "__restrict",
        "const __restrict",
        "volatile __restrict",
        "const volatile __restrict",
        "__unaligned",
        "const __unaligned",
        "volatile __unaligned",
        "const volatile __unaligned",
        "__restrict __unaligned",
        "const __restrict __unaligned",
        "volatile __restrict __unaligned",
        "const volatile __restrict __unaligned",
    };
    return spellings[static_cast<size_t>(cv.const_) |
                     (static_cast<size_t>(cv.volatile_) << 1) |
                     (static_cast<size_t>(cv.restrict_) << 2) |
                     (static_cast<size_t>(cv.unaligned_) << 3)];
}

/* [dcl.fct]/1: a function type's or function's ref-qualifier */
enum class RefQualifier : uint8_t { None, Lvalue, Rvalue };

/* [dcl.fct]/1, /8: what a function type has beside its return and
   parameter types; (bit-fields: two bytes of its record's padding;
   named where one is made: g++ 14 takes no braced list alone for it) */
struct FunctionQualifiers {
    /* the cv-qualifier-seq and ref-qualifier, of a type that only a
       non-static member function has ([dcl.fct]/6) */
    CvQualifiers cv;
    RefQualifier ref : 2 = RefQualifier::None;
    /* [dcl.fct]/3: the parameter-type-list ends in an ellipsis */
    bool variadic : 1 = false;
    /* [except.spec]/1: a non-throwing exception specification */
    bool non_throwing : 1 = false;
    /* [temp.dep.type]/7: a value-dependent one, of a template's type */
    bool dependent_noexcept : 1 = false;
    CallingConvention convention : 3 = CallingConvention::Standard;
    /* it has a cv-qualifier-seq or a ref-qualifier */
    constexpr bool of_object() const
    {
        return cv.any() || ref != RefQualifier::None;
    }
    friend constexpr bool operator==(FunctionQualifiers,
                                     FunctionQualifiers) = default;
};

/* a type as storage's records hold it, without the storage a Type
   carries for its rules (8 bytes, not a Type's 16) */
struct StoredType {
    TypeForm form = TypeForm::Fundamental;
    /* (in what was padding: a cv-qualified type costs no record) */
    CvQualifiers cv;
    /* which()'s low half: all of it but for a _BitInt of more than 32000
       bits, no enumeration's underlying type */
    uint16_t which_low = 0;
    /* (the form says which is there) */
    union Reference {
        /* which()'s high half, of a fundamental type */
        uint32_t which_high;
        Optional<DeclarationIndex> class_;
        Optional<CompoundTypeIndex> compound;
    } reference{.which_high = 0};

    static constexpr StoredType fundamental(FundamentalType which)
    {
        auto number = static_cast<uint32_t>(which);
        return {.form = TypeForm::Fundamental,
                .which_low = static_cast<uint16_t>(number),
                .reference = {.which_high = number >> 16}};
    }
    constexpr FundamentalType which() const
    {
        uint32_t number = which_low;
        if (form == TypeForm::Fundamental)
            number |= reference.which_high << 16;
        return static_cast<FundamentalType>(number);
    }
    static constexpr StoredType of_class(DeclarationIndex declared)
    {
        return {.form = TypeForm::Class, .reference = {.class_ = declared}};
    }
    static constexpr StoredType of_enumeration(DeclarationIndex declared,
                                               FundamentalType underlying)
    {
        return {.form = TypeForm::Enumeration,
                .which_low = static_cast<uint16_t>(underlying),
                .reference = {.class_ = declared}};
    }
    static constexpr StoredType compound(CompoundTypeIndex record)
    {
        return {.form = TypeForm::Compound, .reference = {.compound = record}};
    }
    /* the class's declaration, of a class type */
    constexpr Optional<DeclarationIndex> class_declaration() const
    {
        if (form != TypeForm::Class)
            return none_value;
        return reference.class_;
    }
    /* the enumeration's declaration, of an enumeration type */
    constexpr Optional<DeclarationIndex> enumeration_declaration() const
    {
        if (form != TypeForm::Enumeration)
            return none_value;
        return reference.class_;
    }
    /* the compound type's record, of a compound type */
    constexpr Optional<CompoundTypeIndex> compound_record() const
    {
        if (form != TypeForm::Compound)
            return none_value;
        return reference.compound;
    }
    /* what a hash takes of it: equal types give equal numbers */
    uint32_t hashed() const
    {
        uint32_t parts =
            static_cast<uint32_t>(form) | static_cast<uint32_t>(which()) << 8 |
            uint32_t{cv.const_} << 30 | uint32_t{cv.volatile_} << 31;
        if (auto record = compound_record())
            return common::hash_u64(
                common::pair_key(parts, (*record).hashed()));
        if (form != TypeForm::Fundamental && reference.class_)
            return common::hash_u64(
                common::pair_key(parts, (*reference.class_).hashed()));
        return parts;
    }
    /* one storage's types: the same exactly when the forms and what they
       refer to are, interning having made one record per compound type */
    friend constexpr bool operator==(StoredType a, StoredType b)
    {
        if (a.form != b.form || a.which_low != b.which_low || !(a.cv == b.cv))
            return false;
        switch (a.form) {
        case TypeForm::Fundamental:
            return a.reference.which_high == b.reference.which_high;
        case TypeForm::Class:
        case TypeForm::Enumeration:
            return a.reference.class_ == b.reference.class_;
        case TypeForm::Compound:
            return a.reference.compound == b.reference.compound;
        }
        return false;
    }
};

/* [ext:clang_type_traits]: clang's type transformations, and the keywords
   that spell them, in step */
enum class TypeTransformation : uint8_t {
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
    /* [ext:clang_nullability]: the type itself, where it can have a
       nullability (nullability.h) */
    Nonnull,
    Nullable,
    NullableResult,
    NullUnspecified,
    /* [ext:gnu_restrict]: the type itself, where it is a pointer or a
       reference */
    Restrict,
    /* [ext:gnu_typeof]: decltype of a dependent expression, without the
       reference its value category adds */
    Typeof,
    /* [temp.alias]/2, [impl.clang]: the type the alias template's
       specialization, the operand, names: of a parameter as its declaration
       writes it, for the symbol alone (Context::keeps_aliases) */
    AliasNamed,
};
inline constexpr std::array type_transformation_names{"__remove_cv",
                                                      "__remove_const",
                                                      "__remove_volatile",
                                                      "__remove_restrict",
                                                      "__remove_cvref",
                                                      "__remove_reference_t",
                                                      "__remove_pointer",
                                                      "__remove_extent",
                                                      "__remove_all_extents",
                                                      "__add_pointer",
                                                      "__add_lvalue_reference",
                                                      "__add_rvalue_reference",
                                                      "__decay",
                                                      "__make_signed",
                                                      "__make_unsigned",
                                                      "__underlying_type",
                                                      "_Nonnull",
                                                      "_Nullable",
                                                      "_Nullable_result",
                                                      "_Null_unspecified",
                                                      "__restrict",
                                                      "typeof",
                                                      "alias"};
static_assert(type_transformation_names.size() ==
              static_cast<size_t>(TypeTransformation::AliasNamed) + 1);
constexpr const char *type_transformation_name(TypeTransformation which)
{
    return type_transformation_names[static_cast<size_t>(which)];
}

/* what made a vector type: vector_size, ext_vector_type, or Arm's ACLE's
   attributes of <arm_neon.h>'s types, whose names in the ABI are their own
   (AAPCS64, "Support for Advanced SIMD Extensions") */
enum class VectorKind : uint8_t { Gnu, Extended, Neon, NeonPolynomial };

/* [basic.compound]/1: the kinds of compound type interned so far */
enum class CompoundKind : uint8_t {
    /* [dcl.ptr]: "pointer to T" */
    Pointer,
    /* [ext:clang_blocks] "pointer to block of function type T", the
       element T, a function type: no pointer type */
    BlockPointer,
    /* [dcl.ref]/2: "lvalue reference to T", "rvalue reference to T",
       distinct types */
    LvalueReference,
    RvalueReference,
    /* [dcl.array]/1: "array of N T"; /4: "array of unknown bound of T" */
    Array,
    /* ... of more than 2^32 - 1 elements, `bound` the place of its N */
    WideArray,
    ArrayOfUnknownBound,
    /* [ext:clang_vla] an array whose bound is a run-time value: `bound`
       the position of the expression of it (a std::size_t prvalue,
       evaluated where the array is declared) */
    VariableLengthArray,
    /* [dcl.fct]/1: "function of (parameter-type-list) returning T", the
       element T; `bound` the parameter-type-list's first link (below)
       plus one, 0 for none; the rest in its record's FunctionQualifiers */
    Function,
    /* [dcl.mptr]/1: "pointer to member of class nested-name-specifier of
       type T", the element T; `bound` a ParameterTypeLink's position plus
       one, whose element is the class's type (a dependent one's too) */
    MemberPointer,
    /* [ext:gnu_complex] _Complex T, the element T, a floating-point or
       integer type */
    Complex,
    /* [ext:gnu_vector_size] vector_size: `bound` lanes of the element T;
       [ext:clang_ext_vector_type] ext_vector_type: likewise */
    Vector,
    ExtendedVector,
    /* [impl.clang] neon_vector_type and neon_polyvector_type: likewise */
    NeonVector,
    NeonPolynomialVector,
    /* [ext:clang_matrix_type] matrix_type(R, C): `bound` C columns, each the
       element, an array of R elements */
    Matrix,
    /* ... whose size in bytes, or number of lanes, is value-dependent (or,
       of vector_size, whose T is dependent): `bound` its expression as
       VariableLengthArray's */
    DependentVector,
    DependentExtendedVector,
    /* [ext:clang_bit_int] [temp.dep.type]/7: _BitInt(N) of a value-dependent
       N: `element` int or unsigned int (its signedness), `bound` N's
       expression as VariableLengthArray's */
    DependentBitInt,
    /* [temp.param]/3: the type a type-parameter names, not known until
       its template is instantiated; `bound` its position, as
       TemplateParameterPosition::packed() */
    TemplateTypeParameter,
    /* [ext:clang_pack_indexing]: T...[N]: `element` the pattern naming the
       pack T, `bound` N's expression as VariableLengthArray's */
    PackIndexed,
    /* [temp.dep.type]/7.8: an array whose bound is value-dependent:
       `bound` the bound's expression as VariableLengthArray's */
    DependentBoundArray,
    /* (the head of a function type's parameter links, of a value-dependent
       exception specification: `bound` its expression, as
       VariableLengthArray's, `element` the first parameter's link) */
    DependentExceptionLink,
    /* [temp.dep.expr]/1: the type of a type-dependent expression whose
       type is not known before instantiation (one record) */
    Dependent,
    /* [dcl.spec.auto]/1: the placeholder decltype(auto) (one record) */
    DecltypeAuto,
    /* ... either placeholder with a type-constraint: `element` auto or
       decltype(auto), `bound` the specialization record of the concept's
       template-id, its first argument the placeholder; the second kind,
       one whose other arguments are dependent */
    ConstrainedPlaceholder,
    DependentConstrainedPlaceholder,
    /* [temp.dep.type]/9.6: a simple-template-id of a class template with
       a dependent argument: `bound` its specialization record's position
       (one record per template and argument list, so equal ids are one
       type) */
    DependentSpecialization,
    /* [temp.res]/5, [temp.dep.type]/7.2: `element`::name, the
       nested-name-specifier's type `element` dependent, `bound` the
       name (Name::packed()): typename T::type, A<T>::value's class */
    DependentName,
    /* ... with a template argument list: `element` the DependentName,
       `bound` the specialization record of the list (a list of no
       template, Specializations::pack): T::template X<U> */
    DependentTemplateId,
    /* [dcl.type.elab]: one of those written with a class-key or enum
       (`element`), `bound` the ElaboratedKeyword, which the
       instantiation checks and [abi:mangling.named] keeps */
    DependentElaborated,
    /* [temp.type]/4: "If an expression e is type-dependent, decltype(e)
       denotes a unique dependent type." (one of a signature whose
       operand depends on a parameter at all too, [temp.deduct]/8):
       `bound` its operand's expression, as VariableLengthArray's */
    DependentDecltype,
    /* [temp.variadic]/5: a pack expansion, `element` its pattern: a
       function parameter pack's type ([dcl.fct]/21) */
    PackExpansion,
    /* [ext:clang_type_traits]: a type transformation of the dependent type
       `element`, `bound` which (TypeTransformation) */
    Transformation,
    /* [dcl.type.class.deduct]/1: a placeholder for a deduced class type:
       `bound` the declaration of the class template it names */
    DeducedClass,
    /* [ext:clang_atomic] _Atomic(T), the element T: cv-unqualified,
       neither array, function, reference nor atomic */
    Atomic,
    /* (not a type: one link of a parameter-type-list, its element the
       parameter's type and `bound` the next link plus one, so equal
       lists intern to one link) */
    ParameterTypeLink,
};

class PointerType;
class FunctionType;
class ArrayType;
class ReferenceType;
class MemberPointerType;
class ComplexType;
class VectorType;
class AtomicType;

/* the class-key or enum keyword of an elaborated-type-specifier (class and
   struct name the same classes, [dcl.type.elab]/3) */
enum class ElaboratedKeyword : uint8_t { None, Class, Union, Enum };

/* a fundamental type, a class type ([basic.compound]/1.4) or a compound
   type of its storage */
class Type
{
  public:
    using OwnNone = void;
    /* [dcl.spec.auto]/1: the placeholder auto stands for, in a
       declared type until the initializer has replaced it
       ([dcl.type.auto.deduct]); no type an entity is given */
    static constexpr Type placeholder()
    {
        return Type(FundamentalType::None);
    }
    bool is_placeholder() const;
    /* [dcl.spec.auto]/1: a placeholder's type-constraint, the concept's
       template-id written (see CompoundKind::ConstrainedPlaceholder) */
    Optional<SpecializationIndex> placeholder_constraint() const;
    Optional<Template> placeholder_concept() const;
    static Type constrained_placeholder(Storage &storage, Type base,
                                        SpecializationIndex written,
                                        bool dependent);
    /* dependent() */
    bool is_undeduced() const;
    /* [dcl.spec.auto]/1: the placeholder decltype(auto) */
    static Type decltype_auto(Storage &storage);
    bool is_decltype_auto() const;
    /* whether either placeholder is in the type */
    bool has_placeholder() const;
    /* [ext:clang_vla] an array of a run-time bound, or one of such arrays:
       its size is known only at run time */
    bool is_variably_sized() const;
    /* [ext:clang_vla] a variably modified type: variably sized, or a
       pointer, reference, pointer to member or array of one */
    bool is_variably_modified() const;
    /* [basic.fundamental]: the fundamental type `which` */
    static constexpr Type fundamental(FundamentalType which)
    {
        return Type(which);
    }
    /* [class.pre]/1: "A class is a type" */
    static Type of_class(Declaration declared);
    /* [dcl.enum]/1: "An enumeration is a distinct type", of an
       enumeration whose underlying type is known */
    static Type of_enumeration(Enumeration declared);
    /* [dcl.ptr]/1: "pointer to" `pointee`, interned in `storage`, which a
       class or compound pointee must be of */
    static Type pointer_to(Storage &storage, Type pointee);
    /* [dcl.mptr]/1: "pointer to member of" `class_` "of type" `member`,
       interned in `storage` (`class_` cv-unqualified) */
    static Type member_pointer_to(Storage &storage, Type class_, Type member);
    /* [ext:gnu_complex]: _Complex `part` */
    static Type complex_of(Storage &storage, Type part);
    /* [ext:clang_atomic]: _Atomic(`value`) */
    static Type atomic_of(Storage &storage, Type value);
    /* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: `lanes` of
       `element` (cv-unqualified) */
    static Type matrix_of(Storage &storage, Type column, uint32_t columns);
    static Type vector_of(Storage &storage, Type element, uint32_t lanes,
                          VectorKind kind);
    /* ... of the value-dependent `size`: a GNU vector's bytes, an extended
       one's lanes */
    static Type dependent_vector_of(Storage &storage, Type element,
                                    ExpressionIndex size, bool extended);
    /* [ext:clang_bit_int]: _BitInt of the value-dependent `width` */
    static Type dependent_bit_int(Storage &storage, ExpressionIndex width,
                                  bool is_unsigned);
    bool is_dependent_bit_int() const;
    /* ... its width and signedness (of one) */
    ExpressionIndex bit_int_width_expression() const;
    bool bit_int_expression_unsigned() const;
    /* [dcl.ref]/1: "lvalue reference to" or "rvalue reference to"
       `referred`, interned in `storage`; [dcl.ref]/6: a reference to a
       reference collapses (an lvalue reference if either is), and
       [dcl.ref]/1: cv-qualifiers on the referred reference are ignored */
    static Type reference_to(Storage &storage, Type referred, bool lvalue);
    /* [dcl.array]/1: "array of `n` `element`", interned in `storage`;
       [basic.type.qualifier]/3: the element keeps the cv */
    static Type array_of(Storage &storage, Type element, uint64_t n);
    /* `type` with `added` qualifiers too, an array's on its elements
       ([basic.type.qualifier]/3), its records interned in `storage` */
    static Type qualified_in(Storage &storage, Type type, CvQualifiers added);
    /* [dcl.fct]/1: "function of (`parameters`) `qualifiers` returning
       `returns`", interned in `storage`; the parameters'
       types as [dcl.fct]/5 forms the parameter-type-list (adjusted,
       top-level cv deleted: the caller's) */
    static Type
    function_of(Storage &storage, Type returns,
                CheckedSpan<const Type> parameters,
                FunctionQualifiers qualifiers = FunctionQualifiers(),
                Optional<ExpressionIndex> condition = none_value);
    /* [dcl.array]/4: "array of unknown bound of `element`" */
    static Type array_of_unknown_bound(Storage &storage, Type element);
    /* [ext:clang_vla] an array of `element` whose bound is the value of
       the expression `bound` */
    static Type array_of_variable_bound(Storage &storage, Type element,
                                        ExpressionIndex bound);
    /* [temp.param]/3: the type the type-parameter at `position` names */
    static Type template_parameter(Storage &storage,
                                   TemplateParameterPosition position);
    /* [temp.dep.expr]/1: the type of an expression whose type depends
       on a template parameter in a way not yet known */
    static Type dependent(Storage &storage);
    /* [temp.dep.type]/9.6: the dependent simple-template-id recorded as
       `specialization` */
    static Type dependent_specialization(Storage &storage,
                                         SpecializationIndex specialization);
    inline Optional<SpecializationIndex> as_dependent_specialization() const;
    /* the same, as the specialization (its template and arguments) */
    Optional<Specialization> dependent_specialization() const;
    /* [temp.res]/5: a name whose meaning waits for the instantiation, of
       the dependent type `qualifier` (the placeholder: of a dependent
       object, none written), with the template argument list `arguments`
       (none: no `<...>`; of a conversion-function-id, the type converted
       to) */
    static Type
    dependent_name(Storage &storage, Type qualifier, Name name,
                   Optional<SpecializationIndex> arguments = {},
                   ElaboratedKeyword keyword = ElaboratedKeyword::None);
    /* [temp.type]/4: decltype(`operand`), of a dependent operand */
    static Type dependent_decltype(Storage &storage, ExpressionIndex operand);
    Optional<ExpressionIndex> as_dependent_decltype() const;
    /* [ext:clang_pack_indexing]: `pattern`...[`index`]; of one, its pattern
       and its index */
    static Type pack_indexed(Storage &storage, Type pattern,
                             ExpressionIndex index);
    Optional<Type> as_pack_indexed() const;
    ExpressionIndex pack_index() const;
    /* [temp.variadic]/5: the expansion of `pattern`; the pattern of one */
    static Type block_pointer_to(Storage &storage, Type function);
    /* ... the function type of one */
    Optional<Type> as_block_pointer() const;
    static Type pack_expansion(Storage &storage, Type pattern);
    Optional<Type> as_pack_expansion() const;
    /* [ext:clang_type_traits]: __remove_cv(T), ... of a dependent T */
    static Type transformation(Storage &storage, TypeTransformation which,
                               Type operand);
    struct TransformationParts;
    Optional<TransformationParts> as_transformation() const;
    struct DependentNameParts;
    Optional<DependentNameParts> as_dependent_name() const;
    /* a DependentName's template argument list */
    Optional<Specialization> dependent_name_arguments() const;
    /* [dcl.type.class.deduct]/1: the placeholder that the name of the class
       template `of` is, and the template one names */
    static Type deduced_class(Storage &storage, DeclarationIndex of);
    inline Optional<Template> as_deduced_class() const;
    /* [temp.dep.type]/7: a dependent type: a template parameter, or a
       type made from one */
    inline bool is_dependent() const;
    /* [temp.dep.type]/9: ... or one that names a class or enumeration of a
       template's definition, another type in each instantiation (members
       of the current instantiation are looked up all the same, /4) */
    bool is_instantiation_dependent() const;
    /* the position of the type-parameter it is, of a template
       parameter's type */
    Optional<TemplateParameterPosition> as_template_parameter() const;
    /* [temp.dep.type]/7.8: "array of `bound` `element`", `bound`
       value-dependent */
    static Type array_of_dependent_bound(Storage &storage, Type element,
                                         ExpressionIndex bound);
    /* the type a record holds, with the storage it is in: for storage
       alone, as Handle::index() */
    static Type bound(const Storage &storage, StoredType stored)
    {
        Type type;
        type.stored_ = stored;
        if (stored.form != TypeForm::Fundamental)
            type.home = &storage;
        return type;
    }
    /* what a record holds of it */
    constexpr StoredType stored() const
    {
        return stored_;
    }
    /* [basic.type.qualifier]/1: its cv-qualifiers, at its own level */
    /* [basic.type.qualifier]/3: "An array type whose elements are
       cv-qualified is also considered to have the same
       cv-qualifications" (an array's own StoredType has none) */
    constexpr CvQualifiers qualifiers() const
    {
        if (stored_.form == TypeForm::Compound)
            return compound_qualifiers();
        return stored_.cv;
    }
    constexpr bool is_const() const
    {
        return qualifiers().const_;
    }
    constexpr bool is_volatile() const
    {
        return qualifiers().volatile_;
    }
    /* [basic.type.qualifier]/1: the type with `added` qualifiers too
       (those it has stay: a cv-qualifier added twice is one) */
    constexpr Type qualified(CvQualifiers added) const
    {
        if (stored_.form == TypeForm::Compound)
            return compound_qualified(added, true);
        Type type = *this;
        type.stored_.cv = stored_.cv | added;
        return type;
    }
    /* [basic.type.qualifier]/1: "the cv-unqualified version" */
    constexpr Type unqualified() const
    {
        if (stored_.form == TypeForm::Compound)
            return compound_qualified({}, false);
        Type type = *this;
        type.stored_.cv = {};
        return type;
    }
    /* [basic.fundamental]/1, /2: (cv) int, a standard signed integer
       type (another cv-qualification is the same question; `int` alone
       asks qualifiers() too) */
    constexpr bool is_int() const
    {
        return stored_.form == TypeForm::Fundamental &&
               stored_.which() == FundamentalType::Int;
    }
    /* [basic.fundamental]/13: cv void */
    /* [impl.clang]: WebAssembly's __externref_t */
    constexpr bool is_externref() const
    {
        return stored_.form == TypeForm::Fundamental &&
               stored_.which() == FundamentalType::Externref;
    }
    /* [impl.clang]: a vector of Arm's scalable extension, __SVInt8_t */
    constexpr bool is_scalable() const
    {
        return stored_.form == TypeForm::Fundamental &&
               stored_.which() >= FundamentalType::SveInt8 &&
               stored_.which() <= FundamentalType::SveUint8x2;
    }
    /* ... of two vectors, one after the other */
    constexpr bool is_scalable_pair() const
    {
        return stored_.form == TypeForm::Fundamental &&
               stored_.which() == FundamentalType::SveUint8x2;
    }
    /* ... of one bit for each byte of a vector, in a p register */
    constexpr bool is_scalable_predicate() const
    {
        return stored_.form == TypeForm::Fundamental &&
               (stored_.which() == FundamentalType::SveBool ||
                stored_.which() == FundamentalType::SveCount);
    }
    constexpr bool is_sizeless() const
    {
        return is_externref() || is_scalable();
    }
    constexpr bool is_void() const
    {
        return stored_.form == TypeForm::Fundamental &&
               stored_.which() == FundamentalType::Void;
    }
    /* [basic.fundamental]/11: an integral type: bool, the character
       types, and the signed and unsigned integer types, extended ones
       ([basic.fundamental]/5) included */
    constexpr bool is_integral() const;
    /* [basic.fundamental]/12: a floating-point type, extended ones
       ([basic.extended.fp]) included */
    constexpr bool is_floating_point() const;
    /* [ext:gnu_int128] __int128 or unsigned __int128 */
    constexpr bool is_int128() const
    {
        return is_integral() &&
               (representation() == FundamentalType::Int128 ||
                representation() == FundamentalType::UnsignedInt128);
    }
    /* [basic.fundamental]/12: "Integral and floating-point types are
       collectively termed arithmetic types" */
    constexpr bool is_arithmetic() const
    {
        return is_integral() || is_floating_point();
    }
    /* [basic.types]/9: arithmetic types, enumeration types,
       pointer types, pointer-to-member types, std::nullptr_t, and their
       cv-qualified versions */
    constexpr bool is_scalar() const;
    /* [basic.fundamental]: which fundamental type (None: another form,
       an enumeration's too).  A category, not a representation: the
       representation of an enumeration's values is representation() */
    constexpr FundamentalType fundamental_type() const
    {
        if (stored_.form != TypeForm::Fundamental)
            return FundamentalType::None;
        return stored_.which();
    }
    /* [basic.fundamental]/7, /9: a type whose values are a byte's: a narrow
       character type */
    constexpr bool is_byte_character() const
    {
        FundamentalType f = fundamental_type();
        return f == FundamentalType::Char || f == FundamentalType::SignedChar ||
               f == FundamentalType::UnsignedChar ||
               f == FundamentalType::Char8T;
    }
    /* the fundamental type whose values represent this type's: its own,
       or an enumeration's underlying type ([basic.fundamental]/10,
       [dcl.enum]/8: the same representation); None of another form */
    constexpr FundamentalType representation() const
    {
        if (stored_.form != TypeForm::Fundamental &&
            stored_.form != TypeForm::Enumeration)
            return FundamentalType::None;
        return stored_.which();
    }
    /* the class, for a class type */
    Optional<Class> as_class() const;
    /* [dcl.enum]: an enumeration type */
    constexpr bool is_enumeration() const
    {
        return stored_.form == TypeForm::Enumeration;
    }
    /* the enumeration, for an enumeration type */
    Optional<Enumeration> as_enumeration() const;
    /* [dcl.enum]/2: an unscoped enumeration type */
    bool is_unscoped_enumeration() const;
    /* [dcl.enum]/2: a scoped enumeration type */
    bool is_scoped_enumeration() const
    {
        return is_enumeration() && !is_unscoped_enumeration();
    }
    /* [dcl.ptr]: the pointer type's view, for a pointer type */
    inline Optional<PointerType> as_pointer() const;
    /* [ext:microsoft_calling_convention]: a pointer declared __ptr32 */
    bool is_narrow_pointer() const;
    /* ... that this one or `other` is, a pointer both, and not both are */
    bool changes_width(Type other) const;
    /* [dcl.mptr]: the pointer to member type's view, for one */
    inline Optional<MemberPointerType> as_member_pointer() const;
    /* [ext:gnu_complex]: the complex type's view, for one */
    inline Optional<ComplexType> as_complex() const;
    /* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: the vector
       type's view, for one */
    inline Optional<VectorType> as_vector() const;
    /* [ext:clang_matrix_type]: what one is an array of columns of, which are
       arrays of its elements */
    Optional<Type> matrix_column() const;
    /* ... and how many */
    uint32_t matrix_columns() const;
    /* [ext:clang_atomic]: the atomic type's view, for one */
    inline Optional<AtomicType> as_atomic() const;
    /* ... T of _Atomic(T); another type as it is */
    inline Type atomic_value() const;
    /* [conv.lval]/1: the type of a prvalue read from an object of this
       type: cv-unqualified, and T of an _Atomic(T) that is no class */
    Type loaded_type() const;
    /* the type of an array's elements that are no arrays, or this type */
    Type element_type() const;
    /* [ext:gnu_zero_length_array]: an array of no elements, one of its
       bounds 0 */
    bool has_no_elements() const;
    /* [dcl.array]/4: an array whose bound is neither written nor left to
       an instantiation or the run time */
    bool is_array_of_unknown_bound() const;
    /* its elements' class, or it, has a non-trivial destructor */
    bool is_destroyed_nontrivially() const;
    /* [expr.type]/1: the type a reference refers to, or this type */
    Type without_reference() const;
    /* [dcl.fct]: the function type's view, for a function type */
    inline Optional<FunctionType> as_function_type() const;
    /* [dcl.array]: the array type's view, for an array type (inline as
       as_reference) */
    inline Optional<ArrayType> as_array() const;
    /* [dcl.ref]: the reference type's view, for a reference type
       (inline: rules ask it of every type they meet, most of them no
       compound type) */
    inline Optional<ReferenceType> as_reference() const;
    /* [basic.types]/1: which form it has */
    constexpr TypeForm form() const
    {
        return stored_.form;
    }
    /* [basic.types]/5: "Incompletely-defined object types and cv void are
       incomplete types": a class declared but not (yet) defined, void */
    bool is_complete() const;
    /* [basic.types]: the two are the same type: a class is its
       declaration's index in its storage, so the same index in another
       storage is another class (a fundamental type has no storage) */
    friend constexpr bool operator==(Type a, Type b)
    {
        return a.home == b.home && a.stored_ == b.stored_;
    }

  private:
    /* (Optional<Type>'s empty state alone, and a projection's) */
    template <typename T> friend class cplusplus::Optional;
    /* (HasOwnNone: a form that no type has) */
    static constexpr auto no_form = static_cast<TypeForm>(0xff);
    constexpr bool is_none() const
    {
        return stored_.form == no_form;
    }
    constexpr void become_none(uint32_t number)
    {
        home = {};
        stored_ = {.form = no_form, .reference = {.which_high = number}};
    }
    constexpr uint32_t none_number() const
    {
        return stored_.reference.which_high;
    }
    friend class PointerType;
    friend class ReferenceType;
    friend class MemberPointerType;
    friend class ComplexType;
    friend class VectorType;
    friend class AtomicType;
    Optional<AtomicType> compound_as_atomic() const;
    Optional<ReferenceType> compound_as_reference() const;
    Optional<MemberPointerType> compound_as_member_pointer() const;
    Optional<ComplexType> compound_as_complex() const;
    Optional<VectorType> compound_as_vector() const;
    Optional<ArrayType> compound_as_array() const;
    Optional<FunctionType> compound_as_function_type() const;
    Optional<PointerType> compound_as_pointer() const;
    CvQualifiers compound_qualifiers() const;
    /* `added` to the type's qualifiers, or (`keep` false) none; not of an
       array (Type::qualified_in) */
    Type compound_qualified(CvQualifiers added, bool keep) const;
    friend class ArrayType;
    friend class FunctionType;
    Type() = default;
    explicit constexpr Type(FundamentalType which)
    {
        stored_ = StoredType::fundamental(which);
    }
    /* the storage a class or compound type is in (none: a fundamental
       type, which needs none) */
    const Storage *home{};
    StoredType stored_;
};

/* [dcl.ptr]/1: a pointer type, "pointer to T" */
class PointerType
{
  public:
    /* T, the type pointed to */
    inline Type pointee() const;
    /* the pointer type itself */
    constexpr Type type() const
    {
        return pointer;
    }

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    PointerType() = default;
    explicit PointerType(Type pointer) : pointer(pointer)
    {
    }
    Type pointer;
};

/* [dcl.mptr]/1: a pointer to member type, "pointer to member of class C of
   type T" */
class MemberPointerType
{
  public:
    /* C's type (cv-unqualified; a dependent type in a template) */
    Type class_type() const;
    /* T: a function type for a pointer to member function */
    Type member_type() const;
    bool to_function() const;
    constexpr Type type() const
    {
        return pointer;
    }

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    MemberPointerType() = default;
    explicit MemberPointerType(Type pointer) : pointer(pointer)
    {
    }
    Type pointer;
};

/* [ext:gnu_complex]: a complex type, a real and an imaginary part */
class ComplexType
{
  public:
    /* the type of each part */
    Type part() const;

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    ComplexType() = default;
    explicit ComplexType(Type complex) : complex(complex)
    {
    }
    Type complex;
};

/* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: a vector type */
class VectorType
{
  public:
    VectorKind kind() const;
    /* one of <arm_neon.h>'s */
    bool is_neon() const
    {
        return kind() == VectorKind::Neon ||
               kind() == VectorKind::NeonPolynomial;
    }
    /* the type of each lane (cv-unqualified) */
    Type element() const;
    /* how many (of a dependent size: none yet) */
    uint32_t lanes() const;
    /* ext_vector_type's, not vector_size's */
    bool is_extended() const;
    bool has_dependent_size() const;
    /* ... a GNU vector's bytes, an extended one's lanes */
    ExpressionIndex dependent_size() const;
    constexpr Type type() const
    {
        return vector;
    }

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    VectorType() = default;
    explicit VectorType(Type vector) : vector(vector)
    {
    }
    Type vector;
};

/* [ext:clang_atomic]: _Atomic(T) */
class AtomicType
{
  public:
    /* T (cv-unqualified) */
    Type value() const;

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    AtomicType() = default;
    explicit AtomicType(Type atomic) : atomic(atomic)
    {
    }
    Type atomic;
};

/* [dcl.fct]/1: a function type */
class FunctionType
{
  public:
    Type return_type() const;
    /* [dcl.fct]/1: its cv-qualifier-seq, ref-qualifier, ellipsis and
       exception specification */
    FunctionQualifiers qualifiers() const;
    /* [dcl.fct]/3: ends in an ellipsis */
    bool is_variadic() const
    {
        return qualifiers().variadic;
    }
    /* [except.spec]/1: a non-throwing exception specification */
    bool is_noexcept() const
    {
        return qualifiers().non_throwing;
    }
    /* the same type but for its qualifiers */
    Type with_qualifiers(Storage &storage, FunctionQualifiers given) const;
    /* [conv.fctptr]/1: the same type, "function" for "noexcept
       function" */
    Type without_noexcept(Storage &storage) const;
    /* the parameter-type-list's types, in order, for a range-for (read
       from the interned list in place: no copy) */
    class ParameterTypes;
    ParameterTypes parameter_types() const;
    /* (dependent_noexcept) its constant-expression */
    ExpressionIndex dependent_exception() const;
    Type type() const
    {
        return function;
    }

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    FunctionType() = default;
    explicit FunctionType(Type function) : function(function)
    {
    }
    Type function;
};

/* a function type's parameter types, each found from the one before it */
class FunctionType::ParameterTypes
{
  public:
    class Iterator : public ForwardIterator<Iterator, Type>
    {
      public:
        Iterator() = default;
        Type operator*() const;
        Iterator &operator++();
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.link == b.link;
        }

      private:
        friend class FunctionType::ParameterTypes;
        Iterator(const Storage *storage, uint32_t link)
            : storage(storage), link(link)
        {
        }
        const Storage *storage{};
        /* the link to the next parameter type; 0 after the last */
        uint32_t link = 0;
    };
    Iterator begin() const
    {
        return {storage, first};
    }
    Iterator end() const
    {
        return {storage, 0};
    }
    bool empty() const
    {
        return first == 0;
    }

  private:
    friend class FunctionType;
    ParameterTypes(const Storage *storage, uint32_t first)
        : storage(storage), first(first)
    {
    }
    const Storage *storage;
    uint32_t first;
};

/* [dcl.array]: an array type, "array of N T" or of unknown bound */
class ArrayType
{
  public:
    /* T, the element type */
    Type element() const;
    /* [dcl.array]/4: the bound N, absent for an unknown bound */
    bool has_bound() const;
    uint64_t bound() const;
    /* [ext:clang_vla] a variable length array, and the expression of its
       bound */
    bool is_variable() const;
    ExpressionIndex variable_bound() const;
    /* [temp.dep.type]/7.8: its bound is value-dependent, the expression
       dependent_bound() */
    bool has_dependent_bound() const;
    bool states_bound() const
    {
        return has_bound() || has_dependent_bound();
    }
    ExpressionIndex dependent_bound() const;
    constexpr Type type() const
    {
        return array;
    }

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    ArrayType() = default;
    explicit ArrayType(Type array) : array(array)
    {
    }
    Type array;
};

/* [dcl.ref]/1: a reference type, "reference to T" */
class ReferenceType
{
  public:
    /* T, the type referred to */
    inline Type referred() const;
    /* [dcl.ref]/2: declared with & (else &&) */
    bool is_lvalue() const;
    /* the reference type itself */
    constexpr Type type() const
    {
        return reference;
    }

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    ReferenceType() = default;
    explicit ReferenceType(Type reference) : reference(reference)
    {
    }
    Type reference;
};

inline Optional<ArrayType> Type::as_array() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_array();
}

inline Optional<PointerType> Type::as_pointer() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_pointer();
}

inline Optional<MemberPointerType> Type::as_member_pointer() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_member_pointer();
}

inline Optional<ComplexType> Type::as_complex() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_complex();
}

/* [ext:clang_ext_vector_type]: an extended vector of bool, a bit a lane */
/* a value of the type is an object's, of several parts: a class's, a
   vector's or a complex number's */
bool is_object_value(Type type);

inline bool is_bool_vector(VectorType vector)
{
    Type element = vector.element();
    return element.form() == TypeForm::Fundamental &&
           element.fundamental_type() == FundamentalType::Bool;
}

inline Optional<VectorType> Type::as_vector() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_vector();
}

inline Optional<AtomicType> Type::as_atomic() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_atomic();
}

inline Type Type::atomic_value() const
{
    if (auto atomic = as_atomic())
        return atomic->value();
    return *this;
}

inline Optional<FunctionType> Type::as_function_type() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_function_type();
}

inline bool MemberPointerType::to_function() const
{
    return static_cast<bool>(member_type().as_function_type());
}

inline Optional<ReferenceType> Type::as_reference() const
{
    if (stored_.form != TypeForm::Compound)
        return none_value;
    return compound_as_reference();
}

constexpr bool Type::is_integral() const
{
    if (stored_.form != TypeForm::Fundamental)
        return false;
    if (is_bit_int(stored_.which()))
        return true;
    switch (stored_.which()) {
    /* [basic.fundamental]/11: "bool, char, wchar_t, char8_t, char16_t,
       char32_t, and the signed and unsigned integer types" */
    case FundamentalType::Bool:
    case FundamentalType::Char:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
    case FundamentalType::SignedChar:
    case FundamentalType::ShortInt:
    case FundamentalType::Int:
    case FundamentalType::LongInt:
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedChar:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::UnsignedInt:
    case FundamentalType::UnsignedLongInt:
    case FundamentalType::UnsignedLongLongInt:
    /* [basic.fundamental]/5: the extended integer types
       ([ext:gnu_int128], [ext:clang_bit_int]) */
    case FundamentalType::Int128:
    case FundamentalType::UnsignedInt128:
    case FundamentalType::BitPreciseInt:
    case FundamentalType::UnsignedBitPreciseInt:
        return true;
    default:
        return false;
    }
}

constexpr bool Type::is_floating_point() const
{
    if (stored_.form != TypeForm::Fundamental)
        return false;
    switch (stored_.which()) {
    /* [basic.fundamental]/12: "three standard floating-point types:
       float, double, and long double" */
    case FundamentalType::Float:
    case FundamentalType::Double:
    case FundamentalType::LongDouble:
    /* [basic.extended.fp]: the extended ones ([ext:clang_float16]) */
    case FundamentalType::Float16:
    case FundamentalType::Bfloat16:
    case FundamentalType::Fp16:
    case FundamentalType::Float128:
        return true;
    default:
        return false;
    }
}

constexpr bool Type::is_scalar() const
{
    if (form() == TypeForm::Fundamental)
        return is_arithmetic() ||
               fundamental_type() == FundamentalType::StdNullptrT ||
               is_externref();
    if (form() == TypeForm::Enumeration)
        return true;
    /* [ext:gnu_complex]: a complex type is one ([impl.clang]) */
    return as_pointer() || as_member_pointer() || as_complex() ||
           as_block_pointer();
}

struct Type::TransformationParts {
    Type operand;
    TypeTransformation which = TypeTransformation::RemoveCv;
};
/* the parts of a DependentName type */
struct Type::DependentNameParts {
    Type qualifier;
    Name name;
    Optional<SpecializationIndex> arguments;
    ElaboratedKeyword keyword = ElaboratedKeyword::None;
};

} // namespace cplusplus::sema
