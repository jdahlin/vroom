/*
 * sema.h: semantic analysis of a translation unit's syntax tree: [lex.phases]/1.7 "syntactically and semantically
 * analyzed".
 *
 * Analysis does not annotate the syntax tree.  It builds the semantic
 * program: the types (one record per distinct type), the entities with
 * their declarations, and from step S1 a typed tree per initializer and
 * function body.  Like the syntax tree these are arrays the translation
 * unit owns, referred to by 32-bit indexes, with nothing global.
 *
 * A construct whose rules are not written yet is not guessed at: its
 * declaration's result is `unsupported`, with the subclause that owns the
 * rules, and the declaration contributes nothing.  The count over a corpus
 * is the work list, and is zero when analysis is complete.
 */
#ifndef VCC_CPLUSPLUS_SEMA_H
#define VCC_CPLUSPLUS_SEMA_H

#include "common/int128.h"
#include "common/attributes.h"
#include "common/bytes.h"
#include "common/constant-arithmetic.h"
#include "frontend/cplusplus/parse.h"
#include "frontend/cplusplus/syntax.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/stable-array.h"
#include "frontend/cplusplus/sema/enum-properties.h"
#include "common/fail.h"
#include "frontend/cplusplus/flags.h"
#include "port/cpu.h"
#include <algorithm>
#include <concepts>
#include <cstddef>
#include <source_location>

namespace cplusplus
{

/* ---- types -------------------------------------------------------------- */

/* a type of the translation unit's type table; 0 is no type */
using TypeIndex = TableIndex<struct TypeTag>;

/* [basic.type.qualifier]/1: "a const-qualified version, a
   volatile-qualified version, and a const-volatile-qualified version";
   [ext:gnu_restrict]'s __restrict, on pointers only, a third */
enum class Qualifier : uint8_t {
    Const = 1,
    Volatile = 2,
    Restrict = 4,
    /* [ext:microsoft_unaligned] */
    Unaligned = 8,
};
template <> inline constexpr bool is_flag_enum<Qualifier> = true;
using Qualifiers = Flags<Qualifier>;
inline constexpr Qualifiers cv_none = {};
inline constexpr Qualifier cv_const = Qualifier::Const;
inline constexpr Qualifier cv_volatile = Qualifier::Volatile;
inline constexpr Qualifier cv_restrict = Qualifier::Restrict;
inline constexpr Qualifier cv_unaligned = Qualifier::Unaligned;
/* [dcl.fct]/1: a non-static member function's ref-qualifier */
enum class RefQualifier : uint8_t { None, Lvalue, Rvalue };

/* the cv-qualifiers of a member function's cv-qualifier-seq and
   ref-qualifier: those that qualify `this` */
inline Qualifiers object_cv(Qualifiers member_cv)
{
    return member_cv & (cv_const | cv_volatile);
}

/* a type_index kept in a field that holds other things too (type::bound,
   entity::value) */
inline TypeIndex type_index_in(uint64_t field)
{
    return TypeIndex{static_cast<uint32_t>(field)};
}

/* an entity of the translation unit; 0 is no entity */
using EntityIndex = TableIndex<struct EntityTag>;
/* one of an entity's declarations (EntityDeclaration), 0 for none */
using DeclarationIndex = TableIndex<struct DeclarationTag>;

/* a node of the semantic tree (SemanticTree); 0 is no node */
using SemanticIndex = TableIndex<struct SemanticTag>;

/* one of a node's four slots, for the code that makes a node of any kind
   (expression_node, statement_node): a child node, an entity or a number,
   as the kind's view says */
struct NodeSlot {
    uint32_t bits = 0;
    constexpr NodeSlot() = default;
    constexpr NodeSlot(SemanticIndex node) : bits(node.index())
    {
    }
    constexpr NodeSlot(EntityIndex entity) : bits(entity.index())
    {
    }
    constexpr NodeSlot(uint32_t number) : bits(number)
    {
    }
};

/* an entity_index kept in a field that holds other things too: the core
   under SemanticAnalysis::declared_in_field and the node's typed accessors,
   which are what sema reads */
inline EntityIndex entity_index_in(uint64_t field)
{
    return EntityIndex{static_cast<uint32_t>(field)};
}

/*
 * A possibly cv-qualified type: the cv-unqualified type's index and the
 * qualifiers.  [basic.type.qualifier]/1: "The cv-qualified or
 * cv-unqualified versions of a type are distinct types", but they are one
 * record here, so removing or comparing qualifiers reads no table.
 */
struct QualifiedType {
    uint32_t bits = 0;
    static QualifiedType make(TypeIndex type, Qualifiers cv)
    {
        return {type.index() << 4 | cv.raw()};
    }
    TypeIndex unqualified() const
    {
        return TypeIndex{bits >> 4};
    }
    Qualifiers cv() const
    {
        return Qualifiers::from_raw(static_cast<uint8_t>(bits & 15));
    }
    bool operator==(const QualifiedType &other) const
    {
        return bits == other.bits;
    }
};

/* whether parameters[i] is the type of an earlier parameter: a walk of a
   function type's parameters that answers the same for the same type skips
   it, so that a type whose parameters are one type twice, nested n deep, is
   walked in linear time, not 2^n */
template <class Parameters>
bool parameter_repeats(const Parameters &parameters, uint32_t i)
{
    for (uint32_t j = 0; j < i; j++)
        if (parameters[j] == parameters[i])
            return true;
    return false;
}

struct Type {
    /* [basic.fundamental], and the ways of [basic.compound]/1 to construct a
       compound type */
    enum class Kind : uint8_t {
        None,
        Fundamental,
        Array,           /* [dcl.array] */
        Function,        /* [dcl.fct] */
        Pointer,         /* [dcl.ptr] */
        LvalueReference, /* [dcl.ref] */
        RvalueReference,
        ClassType,       /* [class], unions included; the entity says which */
        Enumeration,     /* [dcl.enum] */
        PointerToMember, /* [dcl.mptr] */
        /* [temp.param]/1: a template-parameter's type (a type parameter);
           made by no analysis yet */
        TemplateParameter,
        /* [temp.dep.type]/9: a type that depends on template parameters
           without being one */
        Dependent,
        /* [dcl.spec.auto]/1: auto or decltype(auto) before deduction */
        Placeholder,
        /* [temp.variadic]/5: a pack expansion whose pattern (operand) names a
           template parameter pack, the type of a function parameter pack
           ([dcl.fct]/21) in a template's own declaration */
        PackExpansion,
        /* [ext:clang_atomic] _Atomic(T): operand T */
        Atomic,
        /* [ext:gnu_complex] _Complex T: operand T, a floating-point type */
        Complex,
        /* [ext:clang_blocks] a block pointer to operand (a function type) */
        BlockPointer,
        /* [ext:clang_bit_int] _BitInt(N): bound N, or entity the non-type
           template-parameter N names in a template's own declaration */
        BitInt,
        /* [ext:clang_ext_vector_type] a vector of bound elements of type
           operand, or of the non-type template-parameter entity's value */
        ExtVector,
        /* [ext:gnu_vector_size] a GNU vector: bound elements of type operand */
        Vector,
        /* [ext:clang_matrix_type] matrix_type(R, C): a matrix of element
           type operand, bound = rows | columns << 32 */
        Matrix,
    };

    Kind kind = Kind::None;
    /* kind fundamental: which */
    FundamentalType fundamental = FundamentalType::None;
    /* function: [dcl.fct]/2 "the parameter-declaration-clause terminates
       with an ellipsis" */
    bool variadic = false;
    /* function: [dcl.fct]/1 "noexcept_opt function of ...": a non-throwing
       exception specification is part of the type since C++17
       ([except.spec]/2, [diff.cpp14.except]/1) */
    bool non_throwing = false;
    /* function: value-dependent noexcept-specifier; entity is the lone
       non-type template parameter when noexcept(B) ([temp.deduct.type]/8),
       or 0 for a general dependent expression */
    bool dependent_noexcept = false;
    /* function: [dcl.fct]/6 the cv-qualifier-seq (cv_const, cv_volatile)
       and the ref-qualifier of a function type that
       is not a member function declaration's own (whose cv-qualifier-seq
       is the entity's member_cv and member_ref): the function type a
       pointer to member
       refers to, a typedef-name's */
    Qualifiers function_cv;
    RefQualifier function_ref = RefQualifier::None;
    /* array: [dcl.array]/1 whether the constant-expression is present (if
       not, an "array of unknown bound of T") */
    bool bound_known = false;
    /* array: the element type; function: the return type; pointer and
       reference: the type pointed or referred to; pointer to member: the
       member's type */
    QualifiedType operand;
    /* class, enumeration: the entity; pointer to member: the class's (0
       for a dependent class, whose type is bound) */
    EntityIndex entity = 0;
    /* placeholder: how it is spelled, and what it is constrained by or
       names ([dcl.spec.auto]/1, [dcl.type.class.deduct]).  The type table
       keeps both in `entity`: the form in the low two bits, the number
       above them; nothing outside these two functions reads them apart */
    enum class PlaceholderForm : uint32_t {
        Auto = 1,
        DecltypeAuto = 2,
        ClassTemplate = 3,
    };
    struct PlaceholderParts {
        PlaceholderForm form;
        /* the concept's slot among the placeholder constraints (0: none),
           or the entity number of the class template named */
        uint32_t number;
    };
    static EntityIndex placeholder_entity(PlaceholderParts parts)
    {
        return EntityIndex{parts.number << 2 |
                           static_cast<uint32_t>(parts.form)};
    }
    PlaceholderParts placeholder() const
    {
        return {.form = static_cast<PlaceholderForm>(entity.index() & 3),
                .number = entity.index() >> 2};
    }
    /* [ext:clang_matrix_type] matrix: the non-type template-parameter the
       columns are (entity is the rows'), or 0 */
    EntityIndex second_entity;
    /* array: the bound N; in a template's own declaration a bound that is
       a non-type template-parameter's name (T[N], [temp.deduct.type]/8's
       T[i]) is that parameter's entity, with bound_known and bound 0; an
       expression naming one (T[N + 1]) has a digest of the expression's tokens
       as bound (a non-deduced context);
       pointer to member of a dependent class ([temp.dep.type]/9): the
       class's type */
    uint64_t bound = 0;
    /* [ext:clang_vla] array: a variable length array, whose bound is the
       semantic-tree node (a prvalue of integral type, evaluated once where
       the array is declared) and whose bound_known is true with bound all
       ones: the type is made once per declaration */
    SemanticIndex variable_bound;
    /* function: the parameter types are parameters[first_parameter ..
       first_parameter + parameter_count) */
    uint32_t first_parameter = 0, parameter_count = 0;
};

/* the builtin of a VectorShuffle node that is c ? a : b with a vector
   condition, its operands the node's list (the builtins' are
   SemanticAnalysis::vector_builtin_kind's) */
inline constexpr uint8_t vector_select_kind = 27;

/* a GNU or an extended vector, whose operators work lane by lane */
inline bool is_vector_kind(Type::Kind kind)
{
    return kind == Type::Kind::Vector || kind == Type::Kind::ExtVector;
}

/*
 * The types of a translation unit.  A type is made once: making it again
 * gives the same index, so two types are the same type exactly when their
 * indexes are equal.
 */
class Types
{
  public:
    Types();
    Types(const Types &) = delete;
    Types &operator=(const Types &) = delete;

    TypeIndex fundamental(FundamentalType which);
    TypeIndex pointer_to(QualifiedType pointee);
    TypeIndex lvalue_reference_to(QualifiedType referred);
    TypeIndex rvalue_reference_to(QualifiedType referred);
    TypeIndex array_of(QualifiedType element, uint64_t bound);
    TypeIndex array_of_unknown_bound_of(QualifiedType element);
    TypeIndex array_of_parameter_bound(QualifiedType element,
                                       EntityIndex parameter,
                                       uint64_t expression = 0);
    /* [ext:clang_vla] element[node], node a run-time bound */
    TypeIndex array_of_variable_bound(QualifiedType element,
                                      SemanticIndex node);
    TypeIndex function(QualifiedType result,
                       CheckedSpan<const QualifiedType> parameters,
                       bool variadic, bool non_throwing = false,
                       Qualifiers function_cv = cv_none,
                       RefQualifier function_ref = RefQualifier::None,
                       bool dependent_noexcept = false,
                       EntityIndex noexcept_param = 0);
    /* the function type f with the qualifiers of [dcl.fct]/6 */
    TypeIndex function_qualified(TypeIndex f, Qualifiers function_cv,
                                 RefQualifier function_ref);
    /* the function type f with a new return type */
    TypeIndex function_returning(TypeIndex f, QualifiedType result);
    /* the function type f with a concrete non_throwing specification */
    TypeIndex function_non_throwing(TypeIndex f, bool non_throwing);
    TypeIndex of_entity(Type::Kind kind, EntityIndex entity);
    TypeIndex pointer_to_member(EntityIndex class_entity, QualifiedType member);
    TypeIndex dependent_pointer_to_member(TypeIndex class_type,
                                          QualifiedType member);
    TypeIndex pack_expansion_of(QualifiedType pattern);
    TypeIndex atomic_of(QualifiedType value);
    TypeIndex complex_of(QualifiedType value);
    TypeIndex block_pointer_to(QualifiedType function);
    TypeIndex bit_int(uint64_t width, EntityIndex parameter, bool is_unsigned);
    TypeIndex vector_of(QualifiedType element, uint64_t count);
    /* a vector of the kind of vector, with element and count */
    TypeIndex vector_like(Type::Kind vector, QualifiedType element,
                          uint64_t count)
    {
        if (vector == Type::Kind::ExtVector)
            return ext_vector_of(element, count, {});
        return vector_of(element, count);
    }
    TypeIndex vector_mask_of(const Type &vector, uint64_t element,
                             bool long_is_64);
    TypeIndex ext_vector_of(QualifiedType element, uint64_t count,
                            EntityIndex parameter);
    /* [ext:clang_matrix_type] a matrix of rows by columns elements */
    TypeIndex matrix_of(QualifiedType element, uint32_t rows, uint32_t columns,
                        EntityIndex rows_parameter = {},
                        EntityIndex columns_parameter = {});

    const Type &operator[](TypeIndex t) const
    {
        return records[t];
    }
    CheckedSpan<const QualifiedType> parameters(TypeIndex t) const
    {
        const Type &r = records[t];
        if (!r.parameter_count)
            return {};
        /* a list is in one of a shared base and this array, never both */
        return {&parameter_lists[r.first_parameter], r.parameter_count};
    }
    /* the number of types, the unused type 0 included */
    uint32_t size() const
    {
        return records.size();
    }

    void freeze(bool protect = false)
    {
        if (protect) {
            records.protect_read_only();
            parameter_lists.protect_read_only();
        }
    }
    void share_from(const Types &base)
    {
        records.share_base(base.records);
        parameter_lists.share_base(base.parameter_lists);
        /* the base's table is read where it is; this one takes the unit's
           own types */
        inherited = base.slots;
        inherited_types = records.size();
        slots.clear();
        slots.resize(64);
        for (TypeIndex &slot : slots)
            slot = TypeIndex{};
    }

  private:
    /* the type equal to t, or t added */
    TypeIndex intern(const Type &t,
                     CheckedSpan<const QualifiedType> parameters);
    uint32_t hash(const Type &t,
                  CheckedSpan<const QualifiedType> parameters) const;
    bool same(const Type &a, CheckedSpan<const QualifiedType> a_parameters,
              TypeIndex b) const;
    void grow();

    StableArray<Type, TypeIndex> records;
    StableArray<QualifiedType> parameter_lists;
    /* open addressing: a type's index, 0 for an empty slot */
    OwnedArray<TypeIndex> slots;
    /* a prefix's table, never written, and the number of its types */
    Optional<const OwnedArray<TypeIndex> &> inherited;
    uint32_t inherited_types = 0;
};

/* ---- entities ----------------------------------------------------------- */

/* [basic.pre]/3: "An entity is a value, object, reference, structured
   binding, function, enumerator, type, class member, bit-field, template,
   template specialization, namespace, or pack."  The kinds a declaration
   introduces; a class member or a bit-field is a variable or a function
   whose scope is a class. */

class SemanticAnalysis;
struct EnumHeadMeaning;
struct EnumeratorSyntax;
struct EnumParts;
struct DeclaredEnumeration;
namespace sema
{
class Class;
struct SubobjectSteps;
struct BaseSteps;
struct MemberSteps;
struct ConstructorSteps;
struct DataMemberSteps;
struct BaseClassSteps;
struct EnumeratorValue;
} // namespace sema

/* whether an evaluation is a constant expression ([expr.const]/11) with a
   value analysis knows, is not one, or analysis cannot tell */
enum class Constness : uint8_t { Constant, NotConstant, Unknown };

/* [class.access]/1: a member's access; inaccessible: none, as a member of a
   class it reaches through a private base ([class.access.base]/1) */
enum class Access : uint8_t { Public, Protected, Private, Inaccessible };
/* [temp.explicit]/2: "An explicit instantiation definition is an explicit
   instantiation that does not begin with the extern keyword" */
/* [over.oper]/1: operator co_await, a keyword, not an operator-or-
   punctuator: the one value of PreprocessingOpOrPunc no token has */
constexpr PreprocessingOpOrPunc co_await_operator =
    PreprocessingOpOrPunc::Count;
/* [basic.stc.dynamic]/1: operator new, operator new[], operator delete
   and operator delete[] */
enum class AllocationFunction : uint8_t {
    None,
    New,
    NewArray,
    Delete,
    DeleteArray
};

/* [ext:gnu_attributes] the GNU attributes analysis has rules for, as a
   function's or variable's flags */
enum class GnuFlag : uint64_t {
    Noinline = 1,
    AlwaysInline = 2,
    Noreturn = 4,
    Weak = 8,
    Used = 16,
    Section = 32,
    Aligned = 64,
    Packed = 128,
    /* nothrow: no code changes, but clang's function type is noexcept */
    Nothrow = 256,
    /* visibility("default"): explicitly default, which -fvisibility= and
       -fvisibility-inlines-hidden do not change [impl.clang]; (also the
       rule of type_visibility, whose "default" has no effect on members) */
    DefaultVisibility = 512,
    /* clang's using_if_exists, on a using-declarator */
    UsingIfExists = 1024,
    /* visibility("hidden"): the symbol is hidden (STV_HIDDEN) */
    HiddenVisibility = 2048,
    /* abi_tag("tag"): the tag is part of the mangled name ([abi:mangling]
       <abi-tag>); the string-literal is the entity's abi_tag */
    AbiTag = 4096,
    /* clang's exclude_from_explicit_instantiation: an explicit
       instantiation of the class leaves the member out */
    ExcludeFromExplicitInstantiation = 8192,
    /* [ext:gnu_library_builtins] __builtin_is_constant_evaluated: a
       manifestly constant evaluation's call is true, any other false */
    IsConstantEvaluated = 16384,
    /* [ext:clang_builtin_functions] coroutine handle builtins */
    CoroutineBuiltin = 1u << 29,
    /* [ext:gnu_library_builtins] a builtin of vcc's C front end
       (__builtin_unreachable, __c11_atomic_thread_fence): lowered to its
       builtin node, no function */
    CompilerBuiltin = 32768,
    /* clang's enable_if with a constant true condition: a function of its
       own, preferred in overload resolution, mangled with
       Ua9enable_ifILb1EE (gnu_attribute_specifier) */
    EnableIf = 65536,
    /* mode(M): the type of the typedef or variable (gnu_mode_type) */
    Mode = 131072,
    /* vector_size(N): the type of the typedef-name or variable */
    VectorSize = 1u << 30,
    /* [ext:gnu_library_builtins] the C library function a __builtin_NAME
       declares implicitly (library_builtin): a declaration of the library's
       own name, with or without noexcept, is of this function, as clang's
       are */
    LibraryFunction = 1048576,
    /* clang's __attribute__((overloadable)): allows static inline fortify
       wrappers over extern C declarations (glibc _FORTIFY_SOURCE=2) */
    Overloadable = 2097152,
    /* [dcl.attr.nouniqueaddr] [[no_unique_address]] (the standard's, not a
       GCC attribute): a non-static data member that may share its bytes
       with another subobject (entity::no_unique_address) */
    NoUniqueAddress = 4194304,
    /* "gnu_inline: This attribute should be used with a function that is
       also declared with the inline keyword ... In C++, this attribute does
       not depend on extern in any way, but it still requires the inline
       keyword to enable its special behavior": the definition is used only
       for inlining, never emitted (glibc's __extern_inline) */
    InlineDefinition = 8388608,
    /* "constructor (priority)", "destructor (priority)": the function runs
       before main, or after it returns or exit is called, as an entry of
       .init_array or .fini_array (the priority is gnu_priority) */
    Constructor = 16777216,
    Destructor = 33554432,
    /* "cleanup (cleanup_function)": a local variable's function, called
       with its address when it goes out of scope (gnu_cleanup) */
    Cleanup = 67108864,
    /* nonnull, with or without argument positions: a null pointer passed
       is not a constant expression (clang), which the evaluator does not
       decide by position: it does not answer for a null argument */
    Nonnull = 1u << 31,
    /* [ext:microsoft_declspec] __declspec(dllimport): on clang's target
       ignored (a warning) except that a variable it declares without an
       initializer is not a definition, as with extern */
    Dllimport = 262144,
    /* clang's require_constant_initialization: on a variable with static
       or thread storage duration, constinit's rule ([dcl.constinit]/2) */
    RequireConstantInitialization = 1u << 27,
    /* clang's unavailable, with or without a message: a use of the function
       or variable is an error, except inside an unavailable function
       (unavailable_use) */
    Unavailable = 1u << 28,
    /* [impl.clang] diagnose_if(condition, "message", "error" | "warning"):
       a call where the condition holds is diagnosed (diagnose_if_call) */
    DiagnoseIf = 524288,
    /* [ext:gnu_attributes] clang's preserve_most and preserve_all: the
       function's definition keeps registers (ast_preserve) */
    PreserveMost = 1ull << 32,
    PreserveAll = 1ull << 33,
    /* nonnull without argument positions: every pointer parameter is nonnull */
    NonnullAll = 1ull << 34,
    /* clang's weak_import: a declaration's symbol is weak, a definition's
       is not */
    WeakImport = 1ull << 40,
    /* [ext:microsoft_declspec] __declspec(thread): _Thread_local's static
       thread storage duration */
    MsThread = 1ull << 41,
    /* clang's nodebug: an inlined copy keeps its caller's line rows
       (<immintrin.h>'s intrinsics, AstSymbolFlagNodebug) */
    Nodebug = 1ull << 35,
    /* no_instrument_function: no -finstrument-functions hooks */
    NoInstrument = 1ull << 36,
    /* clang's uninitialized: a local -ftrivial-auto-var-init leaves */
    Uninitialized = 1ull << 37,
    /* no_stack_protector: the function has no canary */
    NoStackProtector = 1ull << 38,
    /* [ext:microsoft_declspec] __declspec(property(get=, put=)): a member
       that names accessor functions and has no storage */
    MsProperty = 1ull << 39,
    /* clang's pass_object_size on a parameter, recorded on the function: its
       type has information (ExtParameterInfo) no type spelling carries */
    PassObjectSize = 1ull << 42,
    /* [ext:microsoft_declspec] selectany on the Microsoft ABI: a COMDAT
       definition, weak at link time but, unlike GNU weak, usable in
       constant expressions (clang) */
    Selectany = 1ull << 43,
    /* clang's no_destroy: a variable of static or thread storage duration
       whose destructor no exit registers, [impl.clang] */
    NoDestroy = 1ull << 44,
    /* [ext:gnu_attributes] weakref: a weak reference, by the
       declaration's own internal name, to the symbol its alias names (the
       declaration is checked; a use is refused: code generation does not
       make the reference yet) */
    WeakRef = 1ull << 45,
    /* [ext:gnu_attributes] alias ("target"), or weakref ("target"): the
       symbol the declaration names */
    Alias = 1ull << 46,
    /* [ext:clang_attributes] internal_linkage: a function or variable of
       namespace scope has internal linkage, as if declared static (on a
       class or member: not analysed) */
    InternalLinkage = 1ull << 47,
    /* visibility("protected"); HiddenVisibility and DefaultVisibility are
       the attribute's other values */
    ProtectedVisibility = 1ull << 48,
};
template <> inline constexpr bool is_flag_enum<GnuFlag> = true;
using GnuFlags = Flags<GnuFlag>;
/* the GNU attributes of a function's own symbol that analysis carries to
   member functions and function templates */
constexpr GnuFlags gnu_function_symbol_flags =
    GnuFlag::HiddenVisibility | GnuFlag::DefaultVisibility |
    GnuFlag::ProtectedVisibility | GnuFlag::AbiTag |
    GnuFlag::ExcludeFromExplicitInstantiation | GnuFlag::DiagnoseIf |
    GnuFlag::Nonnull | GnuFlag::NonnullAll | GnuFlag::NoInstrument |
    GnuFlag::NoStackProtector | GnuFlag::Unavailable;
/* [impl.clang] type_visibility("default") on a class: its virtual table
   and type_info objects are default whatever -fvisibility= says, its members
   keep theirs (libc++abi's _LIBCXXABI_TYPE_VIS).  A class has no use for
   the coroutine builtin's bit, which it shares. */
constexpr GnuFlags gnu_type_visibility_default = GnuFlag::CoroutineBuiltin;
/* visibility("hidden"), visibility("protected") and visibility("default") */
constexpr GnuFlags gnu_symbol_visibility_flags = GnuFlag::HiddenVisibility |
                                                 GnuFlag::ProtectedVisibility |
                                                 GnuFlag::DefaultVisibility;
/* ... and type_visibility("default") */
constexpr GnuFlags gnu_visibility_flags =
    gnu_symbol_visibility_flags | gnu_type_visibility_default;
/* the attributes a class template's declaration (not its definition) may
   carry without effect: libc++'s _LIBCPP_HIDE_FROM_ABI on struct */
constexpr GnuFlags gnu_class_template_declaration_flags =
    gnu_visibility_flags | GnuFlag::ExcludeFromExplicitInstantiation |
    GnuFlag::AbiTag;
/* noinline, always_inline, noreturn and preserve_most or preserve_all, which
   lowering gives a member function or function template's specialization as a
   non-member's */
constexpr GnuFlags gnu_inline_flags =
    GnuFlag::Noinline | GnuFlag::AlwaysInline | GnuFlag::Noreturn |
    GnuFlag::PreserveMost | GnuFlag::PreserveAll | GnuFlag::Nodebug |
    GnuFlag::NoInstrument | GnuFlag::NoStackProtector;

/* [ext:clang_ext_vector_type] ext_vector_type(N) taken where a declaration
   allows it (an alias-declaration, a typedef): N, or the entity of the
   non-type template-parameter N names */
struct ExtVectorAttribute {
    bool allowed = false;
    uint64_t count = 0;
    EntityIndex parameter = 0;
    /* [ext:clang_matrix_type] matrix_type(rows, columns), both given */
    bool matrix = false;
    uint32_t matrix_rows = 0, matrix_columns = 0;
    EntityIndex matrix_rows_parameter, matrix_columns_parameter;
    bool given() const
    {
        return count || parameter || matrix;
    }
};

struct ExceptionSpecification {
    /* [except.spec]/1: "The exception specification of a function is a
       (possibly empty) set of types, indicating that the function might
       exit via an exception that matches a handler of one of the types in
       the set; the (conceptual) set of all types, used to explicitly allow
       exceptions of any type; or unknown, a dependent or not yet analysed
       specification. */
    enum class Allowance : uint8_t {
        /* no exception-specification written: the entity's implicit one
           (semantic_analysis::resolved_exceptions) */
        Implicit,
        /* value-dependent, or not analysed with the declaration
           ([temp.inst]/15) */
        Unknown,
        /* every exception: noexcept(false), throw(...), none written */
        All,
        /* none: noexcept, noexcept(true), throw() */
        None,
        /* the types of a dynamic-exception-specification */
        Types,
    };

    Allowance allows = Allowance::Implicit;
    /* a noexcept-specifier or dynamic-exception-specification written in
       the declarator ([except.spec]/2) */
    bool written : 1 = false;
    /* allows == none from C++14's throw ( ): a violation calls std::unexpected() ([except.spec]/9
       of C++14), where C++17's throw ( ) is noexcept and terminates */
    bool unexpected_on_violation : 1 = false;
    /* allows == types: semantic_analysis::exception_types[first_type ..
       first_type + type_count) */
    uint16_t type_count = 0;
    uint32_t first_type = 0;
};

struct EnableIfTerm {
    /*
     * [impl.clang] one term of the condition of clang's enable_if, which a
     * function's symbol has as written ([abi:expressions]): a condition is its
     * terms in prefix order, the order they are mangled in
     */
    enum class Kind : uint8_t {
        /* a literal, enumerator, sizeof or alignof: type and value */
        Literal,
        /* a variable or function named: entity */
        External,
        /* the operator op, of one or two operands */
        PrefixOperator,
        BinaryOperator,
        Conditional,
        /* a call: its function (an external term), then argument_end's
           arguments */
        Call,
        ArgumentEnd,
        /* the function's parameter at value (from 1) */
        Parameter,
        /* a form whose mangling is not written: no symbol */
        Unmangled
    };

    Kind kind = Kind::Unmangled;
    SyntaxElement op;
    QualifiedType type;
    /* a literal's value: its magnitude, negative before a negative one */
    uint64_t value = 0;
    bool negative = false;
    EntityIndex entity = 0;
};

/* one attribute's condition, enable_if_terms[first .. first + count), and
   the function's one before it (plus one, 0 at the first) */
struct EnableIfCondition {
    uint32_t previous = 0;
    uint32_t first = 0, count = 0;
};

/* an attribute of an attribute-specifier-seq, alignment-specifier or GNU
   attribute specifier, and analysis's rule for it */
struct AttributeUse {
    SyntaxRef at;
    AttributeRule rule;
};

/*
 * The members of an entity that few entities set (under 2% of a large
 * translation unit's records set any one of them): made on the entity's first
 * write to one (entity::edit), and until then read as the defaults
 * (entity::details).  A member goes here if few records set it.  A write may
 * make a new record, so a reference to details() is not held across one.
 */
struct EntityDetails {
    /* why a declaration that holds names was not analysed, when no rule is
       missing for it: an error in it, or the parser kept it as tokens */
    enum class HeldCause : uint8_t { Refused, IllFormed, NotParsed };

    /* [except.spec]/7: what is known of a default member initializer's
       exceptions */
    enum class InitializerException : uint8_t {
        Unknown,
        CannotThrow,
        MayThrow
    };

    /* specialization: a member explicitly specialized ([temp.expl.spec]/1.3); a
       later explicit instantiation of it has no effect ([temp.explicit]/10) */
    enum class InstantiationKind : uint8_t {
        None,
        Declaration,
        Definition,
        Specialization
    };

    /* a member function with a trailing requires-clause ([dcl.decl]/4):
       the clause, whose constraint orders it against another member of
       its signature ([over.match.best]/2.7); 0 if none or not known */
    SyntaxRef trailing_constraint;
    /* a function with clang's enable_if (gnu_enable_if): its conditions
       (semantic_analysis::enable_if_chains, plus one), 0 if none */
    uint32_t enable_if = 0;
    /* more than one entity record refers to this: a write makes a copy */
    bool shared = false;
    /* the subclause whose missing rules made the declaration that
       hold_names held this name not analysed (declaration() sets it from
       that declaration's first refusal): a use of the name is refused for
       that reason, not for [basic.lookup.unqual] or [temp.names] */
    const char *held_because = "";
    /* with unknown_names: the subclause whose missing rules made the
       declaration that left the scope's names not all known not
       analysed (declaration() sets it), else the using-directive's */
    const char *unknown_because = "";
    uint64_t offset = 0;
    uint64_t size = 0;
    /* a class: [abi:general] its data size (dsize), the size without the
       tail padding a derived class may reuse (its size, for a POD for the
       purpose of layout: [abi:pod]); its direct base classes
       ([class.derived]/2), in the order of the base-specifier-list, are
       semantic_analysis::class_bases[first_base .. first_base +
       base_count) */
    uint64_t data_size = 0;
    uint64_t bit_offset = 0;
    /* a class: [abi:general] nvsize and nvalign, its size and alignment
       without its virtual bases (a base subobject's); for a class
       without virtual bases nvsize is its data size */
    uint64_t nv_size = 0;
    /* an instantiated member function whose body analysis does not support:
       left undefined, and a use of it is refused (body_failures' index
       plus one) */
    uint32_t unsupported_body = 0;
    /* a function whose definition has an error that leaves it invalid
       (clang): a call of it is not a constant expression, silently */
    bool invalid_body = false;
    /* [ext:gnu_attributes] a defined function: the features its target
       attribute and [ext:clang_pragma_attribute] pragmas give it, the offset
       plus one of a string in target_strings (0: none) */
    uint32_t target_features = 0;
    /* [temp.alias]/2, /4: an alias template's specialization kept for its
       dependent arguments (CWG 1558) whose type-id is not dependent: that
       type, which clang mangles ([impl.clang]) */
    QualifiedType alias_expansion;
    /* [expr.const]/3-4: a reference (potentially-constant) whose
       initializer names a variable of static storage duration is usable
       in constant expressions; that variable, which a name of the
       reference designates where it is not odr-used ([basic.def.odr]/5) */
    EntityIndex constant_referent = 0;
    /* [dcl.spec.auto]/13: a function whose return type was deduced: its
       declared return type, with the placeholder, which a redeclaration
       shall use (the entity's type has the deduced one) */
    QualifiedType declared_returns;
    /* a dependent_value that is an expression naming a non-type template
       parameter with no other structure (S<I + 1>): its structure
       (semantic_analysis::expression_structure, hash-consed: one entity
       per structure), 0 for another */
    uint32_t expression = 0;
    /* [basic.scope.hiding]/2: "If a class name or enumeration name and a
       variable, data member, function, or enumerator are declared in the same
       declarative region (in any order) with the same name ..., the class or
       enumeration name is hidden wherever the variable, data member, function,
       or enumerator name is visible.": the class or enumeration this entity's
       name hides in its scope, 0 if none */
    EntityIndex hidden_type = 0;
    /* an anonymous union (or clang's anonymous struct): the unnamed
       member object of it in the enclosing class ([class.union.anon]/1),
       through which a member's name in that class designates it */
    EntityIndex anonymous_object = 0;
    /* a non-static data member: its default member initializer
       ([class.mem]/10: a brace-or-equal-initializer or braced-init-list
       node), 0 if none */
    SyntaxRef default_initializer = 0;
    uint32_t first_base = 0, base_count = 0;
    /* a class: its alignment; a non-static data member: the alignment
       its aligned attribute asks for, 0 if none ([ext:gnu_attributes]) */
    uint32_t alignment = 0;
    /* a class: the alignment its alignment-specifiers ask for, 0 if none
       ([dcl.align]) */
    uint32_t requested_alignment = 0;
    /* a variable: its alignment is that of a typedef-name of its type, not
       one its own declaration asks for */
    bool alignment_of_typedef = false;
    /* a class: the alignment an alignment-specifier of a declaration that
       is no definition asked for, which the definition must repeat
       ([dcl.align]/6); 0 if none */
    uint32_t forward_alignment = 0;
    /* a class or enumeration: [ext:gnu_attributes] the aligned of a
       typedef-name of its own name ([dcl.typedef]/3: typedef struct s
       { } s;), which the name has and an elaborated-type-specifier does
       not; 0 if none */
    uint32_t self_typedef_alignment = 0;
    /* an unnamed class: [dcl.typedef]/9 "the first typedef-name declared
       by the declaration to be that class type ... is used to denote the
       class type ... for linkage purposes only" */
    uint32_t linkage_name = 0;
    /* a constructor: the class's next one, 0 at the last */
    EntityIndex next_constructor = 0;
    /* a function: [over.pre]/1 "When two or more different declarations
       are specified for a single name in the same scope, that name is said
       to be overloaded": the scope's next function of the name, 0 at the
       last.  The name is bound to the first; the others are reached
       through it (overload_set) */
    EntityIndex next_overload = 0;
    /* a member function: a copy of the base class's function that a
       using-declaration brought into a class whose name already denotes the
       functions of another base ([namespace.udecl]/1, /15), which the
       class's chain of the name links without changing the bases' own; the
       function it stands for (overload_set lists that, never the copy) */
    EntityIndex using_shadow_of = 0;
    /* a member function that is the first of its name's chain: the held
       name (held_by_template) of the member function templates of the same
       name in the class, which [temp.mem]/2 overloads with the chain; 0
       if none */
    EntityIndex member_templates = 0;
    /* a function: [dcl.fct.default]/1 the number of its last parameters
       that have a default argument (default_argument) */
    uint32_t default_arguments = 0;
    /* ... and where the default arguments of a function's parameters are in
       semantic_analysis::default_argument_nodes (0: none has one) */
    uint32_t first_default = 0;
    /* a function with unknown_defaults, a member of an implicit
       instantiation: the defaults of its parameters from this position on
       are known (0: none is); a call that gives every argument before it
       relies on no unknown one ([temp.inst]/3: llvm-libc++'s
       unordered_map(n, hf = hasher(), eql = key_equal()) for a hasher with
       no default constructor, called with hf) */
    uint32_t unknown_defaults_through = 0;
    /* ... the position of its first parameter declared with a default
       argument: those before it have none, known or not ([dcl.fct.default]/4:
       llvm-libc++'s unordered_map(n, hf = hasher(), eql = key_equal()) is
       no default constructor, whatever its defaults are) */
    uint32_t unknown_defaults_from = 0;
    /* a class: its user-declared constructors (a chain through
       next_constructor) and destructor, 0 if none */
    EntityIndex first_constructor = 0, destructor = 0;
    /* ... its implicitly-declared and defaulted constructors nothing calls:
       the trivial ones, which copy the bytes or do nothing, and the deleted
       ones; a chain of their own (every_constructor has both) */
    EntityIndex first_uncalled_constructor = 0;
    /* a class: ~X() = default that is trivial, which nothing calls */
    EntityIndex uncalled_destructor = 0;
    /* a class: [temp.mem]/1 the first constructor template it declares
       without defining it (its template-declaration), 0 if none.  Such a
       class has a user-declared constructor; the template is not
       analysed, and a construction of the class that would consider it is
       not either */
    SyntaxRef constructor_template = 0;
    /* a class: the name (not bound) its constructor templates defined in
       it hold as function_templates (member_function_template), 0 if
       none */
    EntityIndex constructor_templates = 0;
    /* a class that is defined: the class-key of its class-specifier */
    TokenIndex class_key = 0;
    /* a class with an explicitly defaulted default constructor (S() = default;):
       the first token of its declaration, for source_location builtins */
    TokenIndex defaulted_default_ctor_at;
    TokenIndex section = 0;
    /* ... gnu_constructor's or gnu_destructor's priority (0: the default)
       and gnu_cleanup's function */
    uint32_t gnu_priority = 0;
    EntityIndex gnu_cleanup = 0;
    uint64_t nonnull_mask = 0; /* nonnull(k): bit k - 1 */
    /* [ext:gnu_asm_labels] a function's or variable's asm label: the
       string-literal that is its symbol, 0 if none */
    TokenIndex asm_label = 0;
    /* [ext:gnu_pragmas] #pragma redefine_extname's name for it (an
       identifier as TokenStream::identifier's), 0 if none */
    uint32_t external_name = 0;
    /* [expr.typeid]: the std::type_info object of this static type (made
       by typeid_object, a variable named _ZTI <type> by the ABI), 0 for
       any other entity */
    TypeIndex typeinfo_of = 0;
    /* [temp.param]/8: a template parameter object (a variable with no
       name, whose symbol the ABI names _ZTA <template-arg>) */
    bool template_parameter_object = false;
    /* a constructor of a class that a using-declarator names a base
       class's constructors for ([namespace.udecl]/3): the base's
       constructor it forwards to ([class.inhctor.init]/1); implicit too */
    EntityIndex inherited_constructor = 0;
    /* a virtual function (virtual_): its slot */
    uint32_t vtable_slot = 0;
    /* a class: [class.virtual]/1 a polymorphic (dynamic, [abi:definitions])
       class: its record in semantic_analysis::dynamic_classes plus one, 0
       if it is none */
    uint32_t dynamic = 0;
    /* a class: its virtual bases, direct and indirect, are
       semantic_analysis::class_virtual_bases[first_virtual_base ..
       first_virtual_base + virtual_base_count), in the order of their
       construction ([class.base.init]/13.1: depth-first left-to-right, a
       base's virtual bases before it) */
    uint32_t first_virtual_base = 0, virtual_base_count = 0;
    uint32_t nv_alignment = 0;
    /* a closure type ([expr.prim.lambda.closure]/1): its lambda-expression
       (0: the class is no closure) and its function call operator */
    SyntaxRef lambda = 0;
    EntityIndex call_operator = 0;
    /* a closure type of an inline variable's initializer: the variable,
       the closure's context ([abi:closure-types]) */
    EntityIndex closure_variable = 0;
    /* a closure type in a default argument of a member function: its
       number plus one among that function's ([abi:closure-types]
       d <number> _) */
    uint32_t default_argument_parameter = 0;
    /* ... of a member function template defined outside its class
       ([impl.clang]: the lambda is the definition's, not the parameter's):
       1 numbered (an inline definition), 2 unique to the translation
       unit ($_N); 0 otherwise (default_argument_closure_context) */
    uint8_t default_argument_definition = 0;
    /* an init-capture's name ([expr.prim.lambda.capture]/6): the variable
       is the closure's non-static data member this names */
    EntityIndex capture_member = 0;
    /* a structured binding ([dcl.struct.bind]): the variable e of its
       declaration (0 while its initializer is analysed, /2) and what it
       names: e's member m_i (/5), the variable r_i (/4), or 0 for e's
       element field (/3); its type is the referenced type */
    EntityIndex binding_object = 0, binding_target = 0;
    /* the variable e: its structured bindings, first_binding ..
       first_binding + binding_count, which name it ([abi:mangle.name]) */
    EntityIndex first_binding = 0;
    uint32_t binding_count = 0;
    uint16_t bit_width = 0;
    /* [ext:gnu_library_builtins] a function that is a compiler builtin
       (gnu_compiler_builtin): its row of the builtin registry
       (ext/gnu/builtin-registry.cpp), 0 if it has none */
    uint16_t gnu_builtin_row = 0;
    /* with no held_because: why the declaration that held the name was
       not analysed, told in a refusal's detail */
    HeldCause held_by = HeldCause::Refused;
    HeldCause unknown_by = HeldCause::Refused;
    /* whether the default member initializer can throw
       ([except.spec]/7), once a constructor
       using it is defined (semantic_analysis::default_member_initializer) */
    InitializerException initializer_throws = InitializerException::Unknown;
    /* [ext.clang] #pragma pack's value where the class was defined: no
       member's alignment exceeds it (0: none) */
    uint8_t max_field_alignment = 0;
    /* an operator function (operator_function): the operator */
    PreprocessingOpOrPunc implemented = {};
    /* ... or one of the allocation and deallocation functions
       ([basic.stc.dynamic]/1) */
    AllocationFunction allocation = AllocationFunction::None;
    /* an enumeration: its EnumProperties (sema::Enumeration's records)
       plus one, 0 before its first is published */
    uint32_t properties = 0;
    /* a function template's specialization, a member function of a class
       template's specialization or such a class: the subject of an
       explicit instantiation ([temp.explicit]/2) declaration (extern) or
       definition */
    InstantiationKind explicitly_instantiated = InstantiationKind::None;
};

/* the defaults: what an entity without details reads */
inline constexpr EntityDetails no_entity_details{};

/* T, as a parameter's type that does not take part in deducing T */
template <typename T> struct MemberValue {
    using type = T;
};

/*
 * An entity's details.  A copy of an entity shares them until either writes
 * one, so a copy of a record keeps its values.
 */
class EntityDetailsPointer
{
  public:
    constexpr EntityDetailsPointer() = default;
    EntityDetailsPointer(const EntityDetailsPointer &other)
        : details(other.share())
    {
    }
    EntityDetailsPointer &operator=(const EntityDetailsPointer &other)
    {
        details = other.share();
        return *this;
    }
    const EntityDetails &read() const
    {
        if (details)
            return *details;
        return no_entity_details;
    }
    /* the details to write: a copy of the shared ones, made in table (the
       entities that own this pointer's record) */
    EntityDetails &write(StableArray<EntityDetails> &table)
    {
        if (!details || details->shared) {
            EntityDetails &made = table.append(read());
            made.shared = false;
            details = made;
        }
        return *details;
    }

  private:
    Optional<EntityDetails &> share() const
    {
        if (details && !details->shared)
            details->shared = true;
        return details;
    }
    Optional<EntityDetails &> details;
};

} // namespace cplusplus

#include "frontend/cplusplus/sema/scope-type.h"

namespace cplusplus
{

struct Entity {
    /* [basic.link]/2 */
    enum class Linkage : uint8_t {
        None,
        Internal,
        External,
    };

    /* [special]: a member function a class's objects are made and ended by */
    enum class SpecialMember : uint8_t { None, Constructor, Destructor };

    enum class Kind : uint8_t {
        None,
        Variable, /* an object or a reference: [basic.pre]/6 */
        StructuredBinding,
        Function,
        Enumerator,
        ClassType,
        Enumeration,
        TypedefName, /* [dcl.typedef]: no entity of its own in the standard's
                         list, but a declared name with a type */
        TemplateEntity,
        TemplateSpecialization,
        NamespaceEntity,
        Pack,
        /* not an entity: [temp.res]/3's typename-specifier with a dependent
           nested-name-specifier, typename Q::name, a member of a type not
           known until instantiation; its type is a type::Kind::dependent of
           it, value the qualifier Q (a type_index), name the identifier */
        DependentMember,
        /* not an entity: [ext:clang_type_traits] a clang-type-transformation
           of a dependent type, __remove_cv(T); its type is a
           type::Kind::dependent of it, value the operand (cv << 32 | its
           type_index), name the keyword's identifier */
        TypeTransformation,
        /* not an entity: [temp.dep.constexpr] a value-dependent template
           argument other than a parameter's name (is_integral<T>::value), in
           a template's own declaration; the template_argument's
           template_entity, its value no parameter's position (UINT32_MAX).
           An instantiation analyses the argument again with its arguments.
           What mangling knows of it is its value, a dependent_value_form and
           what goes with it (below); value 0: an entity of its own, of no
           form.  An operator's operands are entities of this kind too
           (template-argument.cpp, dependent_value_entity). */
        DependentValue,
        /* not an entity: a dependent type in a template's own declaration
           known only by how it is written: [temp.dep.type]/10.3
           decltype(expression) of a type-dependent expression, a builtin
           template's dependent template-id; its type is a type::Kind::dependent
           of it, value the syntax node, one for nodes of the same tokens
           ([temp.over.link]/5: equivalent expressions).  An instantiation
           analyses it again */
        DependentWritten,
        /* not an entity: a block scope or a function parameter scope
           ([basic.scope.block], [basic.scope.param]), the scope the names
           declared in it are bound in */
        BlockScope,
    };

    uint64_t value = 0;
    /* [except.spec]/1: the function's exception specification, compared
       by redeclarations ([except.spec]/4) */
    ExceptionSpecification exceptions;
    /* the preprocessor's identifier number, 0 for an unnamed entity */
    uint32_t name = 0;
    /* the entity whose scope the name is declared in (a namespace, a
       class, a function); 0 at global namespace scope */
    sema::Scope enclosing;
    QualifiedType type;
    /* the declaration that held the name (declaration() sets it), 0 if
       not known: a refusal of a use of the name gives it
       (unsupported_construct::holder) */
    SyntaxRef holder = 0;
    /* a block_scope: the scope whose names it shall not redeclare (the
       function parameter scope for the outermost block of a function
       definition, the scope of a statement's condition for its
       substatements' outermost blocks), and whether that is the parameter
       scope */
    EntityIndex conflicts = 0;
    /* [basic.link]: its declarations, in order, are a chain through
       `declarations`: the first and the last */
    DeclarationIndex first_declaration, last_declaration;
    /* the semantic tree of its definition: a function's
       semantic_node::Kind::FunctionBody, a variable's initializer (0: none) */
    SemanticIndex definition;
    /* a non-static member function: [class.mfct.non-static]/5 the
       cv-qualifier-seq of its declarator, which qualifies `this`, and
       its ref-qualifier ([dcl.fct]/1) */
    Qualifiers member_cv;
    RefQualifier member_ref = RefQualifier::None;
    /* a member function: whether its qualifiers are cv and ref */
    bool has_qualifiers(Qualifiers cv, RefQualifier ref) const
    {
        return member_cv == cv && member_ref == ref;
    }
    bool same_qualifiers(const Entity &other) const
    {
        return has_qualifiers(other.member_cv, other.member_ref);
    }
    /* a non-static data member: its number among the class's and, once
       the class is complete, its offset in bytes ([class.mem]/19,
       [abi:class-types]) */
    uint32_t field = 0;
    /* a class: its non-static data members, in declaration order, are
       semantic_analysis::class_members[first_member .. first_member +
       member_count); its size and alignment once it is complete
       ([class.mem]/6: "A class is considered a completely-defined object
       type ... at the closing } of the class-specifier") */
    uint32_t first_member = 0, member_count = 0;
    /* a function or variable: [ext:gnu_attributes] the GNU attributes
       its declarations gave it (gnu_attribute_flag) and a section
       attribute's string-literal, 0 if none; its aligned attribute's
       alignment is alignment */
    GnuFlags gnu_flags;
    /* ... and an abi_tag attribute's string-literal, 0 if none */
    TokenIndex abi_tag = 0;
    /* a specialization ([temp.spec]): its instantiation record
       (semantic_analysis::instantiations) plus one */
    InstantiationRef instantiation;
    /* a template (template_entity) or a template parameter: its
       function_template record (semantic_analysis::function_templates)
       plus one */
    TemplateRef template_record;
    Kind kind = Kind::None;
    Linkage linkage_of_name = Linkage::None;
    /* [expr.const]/4: a variable usable in constant expressions: whether
       it is (constant, with its value as expression_meaning keeps one),
       is not, or analysis could not tell (unknown) */
    Constness usable = Constness::NotConstant;
    /* [class.access]: a member's access */
    Access access = Access::Public;
    /* a member function that is a constructor ([class.ctor]) or a
       destructor ([class.dtor]); named by its class's name, not bound in
       the class's scope */
    SpecialMember special = SpecialMember::None;
    /* the declaration of the translation unit whose use first needed the
       definition ([temp.inst]/4), 0 if none: an argument-dependent error
       of the instantiated body makes it ill-formed (clang: "in
       instantiation of ... requested here") */
    SyntaxRef member_needed_by = 0;
    EntityDetailsPointer rest;
    const EntityDetails &details() const
    {
        return rest.read();
    }
    /* a class's size in bytes (no_bytes) */
    uint64_t object_size() const
    {
        if (no_bytes)
            return 0;
        return details().size;
    }
    /*
     * The flags, one bit each and together: a translation unit has more than a
     * million records, and a bool of its own among the members above cost a
     * byte and its padding.
     */
    /* [basic.def]/2: a declaration of it was a definition */
    bool defined : 1 = false;
    /* [ext:gnu_zero_length_array] a complete class that takes no bytes (only
       zero-length and flexible arrays, or such classes): details().size,
       nonzero in every complete class, is not its size */
    bool no_bytes : 1 = false;
    /* [temp.inst]/4: a definition deferred until the function is used. */
    bool member_definition_needed : 1 = false, member_body_deferred : 1 = false;
    /* [dcl.constexpr]/1 */
    bool constexpr_ : 1 = false;
    /* [dcl.constexpr]/2: "A function or function template declared with
       the consteval specifier is called an immediate function" (also
       constexpr_ and inline_) */
    bool immediate : 1 = false;
    /* a class: [class.pre]/1 marked final (cannot be a direct base class) */
    bool final_ : 1 = false;
    /* [dcl.inline]: an inline function or variable; [namespace.def]/7: an
       inline namespace */
    bool inline_ : 1 = false;
    /* inline_ only for vague linkage: a class template's member defined
       outside the class without inline ([basic.def.odr]/13), a function
       template's specialization when the template is not inline
       ([temp.inst]); -fvisibility-inlines-hidden leaves them alone
       [impl.clang] */
    bool inline_for_linkage : 1 = false;
    /* an implicitly-declared or defaulted special member that is trivial
       ([class.copy.assign]/9): a use copies the bytes, calling nothing */
    bool trivial : 1 = false;
    /* ... one declared = default on its first declaration: implicit, and
       user-declared but not user-provided ([dcl.fct.def.default]/5) */
    bool defaulted : 1 = false;
    /* a defaulted comparison not declared constexpr: constexpr_ is whether
       it is constexpr-compatible ([dcl.fct.def.default]/3), which a
       redeclaration need not repeat */
    bool constexpr_implicit : 1 = false;
    /* [dcl.fct.def.coroutine]/1: a coroutine, whose body lowering does not
       build */
    bool coroutine : 1 = false;
    /* [class.base.init]/6: a constructor defined as a delegating
       constructor (its definition's sole mem-initializer names its class) */
    bool delegating : 1 = false;
    /* A constructor with an unsatisfied associated constraint. */
    bool constraint_unsatisfied : 1 = false;
    /* a member function of a class template specialization named while
       another class is defined (a CRTP base): its trailing requires-clause is
       not evaluated until the function is used ([temp.constr.decl]/3, as
       clang: the derived class is complete by then) */
    bool constraint_pending : 1 = false;
    /* [over.load]/2: a member function declared with a trailing
       requires-clause (it overloads one that differs in it) */
    bool trailing_requires : 1 = false;
    /* a scope: a declaration analysis did not follow may have brought
       names into it that are not held one by one (a using-directive whose
       namespace is not known, a using-enum-declaration): a name not found
       in it is not known to be undeclared */
    bool unknown_names : 1 = false;
    /* a name hold_names kept with no entity (kind none) because a
       template-declaration or explicit-specialization declared it: what
       it denotes needs [temp]'s rules */
    bool held_by_template : 1 = false;
    /* [expr.const]/4: a variable usable in constant expressions whose
       128-bit integer value `value` cannot hold: usable stays unknown for
       every reader of value, and the evaluator reads the value from
       semantic_analysis::wide_variables */
    bool wide_value : 1 = false;
    /* the same for a long double whose value no double holds: the bits in
       wide_variables, read as binary128 */
    bool long_double_value : 1 = false;
    /* [temp.dep]: in an instantiation, a name whose meaning came from the
       template arguments: a template-parameter's name bound to its
       argument, a local variable, parameter or this declared with one; a
       construct that uses it is argument-dependent (argument_named) */
    bool argument_bound : 1 = false;
    /* a scope (a namespace, 0 the global one, or a block): a
       using-directive appears in it ([namespace.udir]; an unnamed or
       inline namespace's implied one in its enclosing namespace) */
    bool has_using_directive : 1 = false;
    /* a variable: [basic.stc.auto]/1, a local variable not declared static
       (or a parameter) */
    bool automatic : 1 = false;
    /* a variable: [ext:clang_c11_thread_local] declared _Thread_local, of
       thread storage duration ([basic.stc.thread]) with C11's rules */
    bool c11_thread_local : 1 = false;
    /* ... declared thread_local, whose initialization may be dynamic
       ([basic.stc.thread]), not _Thread_local or __thread */
    bool cxx_thread_local : 1 = false;
    /* a variable: [dcl.constinit]/1 declared constinit (by any of its
       declarations) */
    bool constinit_ : 1 = false;
    /* a variable: one of its declarations has an initializer
       ([dcl.constinit]/1's initializing declaration) */
    bool initializer_declared : 1 = false;
    /* a static data member whose in-class initializer waits for a use:
       deferred_static_initializers[value] */
    bool initializer_deferred : 1 = false;
    /* a constexpr variable whose initializer is not a constant expression
       ([dcl.constexpr]/10): not usable in constant expressions, a read of
       it is not constant ([expr.const]/5.8) */
    bool unusable_initializer : 1 = false;
    /* a block_scope: whether conflicts is the function parameter scope */
    bool parameter_scope : 1 = false;
    /* a block_scope: of a template's parameters */
    bool template_scope : 1 = false;
    /* an array of unknown bound whose initializer would give the bound
       ([dcl.array]/7) and was not analysed: its type is not known */
    bool bound_unknown : 1 = false;
    /* a member of a class (enclosing is the class): [class.mem]/3 a
       non-static data member or a non-static member function, which has
       a `this` ([class.this]) */
    bool nonstatic_member : 1 = false;
    /* a member function whose first parameter is an explicit object
       parameter ([dcl.fct]/6, C++23): not a non-static member in the
       sense of having a `this`; its object is its first argument */
    bool explicit_object : 1 = false;
    /* a closure's member for an object (no reference) captured by
       reference ([expr.prim.lambda.capture]/12): it designates that
       object, whose address is known whatever the standard */
    bool captures_object : 1 = false;
    /* a non-static data member declared mutable ([dcl.stc]/8): the type of
       an access to it takes no const from the object ([expr.ref]/6.2) */
    bool mutable_member : 1 = false;
    /* a member: its default member initializer holds a source location
       builtin, folded for a defaulted constructor defined where it is used
       and not where it is declared: the value is not clang's */
    bool initializer_located : 1 = false;
    /* the default member initializer is being analysed ([class.mem]/6) */
    bool initializer_active : 1 = false;
    /* a class: a special member defaulted on its first declaration with a
       specification written that allows exceptions (noexcept(false),
       throw(X)), which the member declared as the implicit one does not
       keep (CWG1778) */
    bool defaulted_member_throws : 1 = false;
    /* a class: its constructors are implicit, trivial and usable, so that
       none is an entity (implicit_special_members) */
    bool bytewise_construction : 1 = false;
    /* a class: its assignment operators are implicit, trivial and usable, so
       that none is an entity (implicit_assignments) */
    bool bytewise_assignment : 1 = false;
    /* [expr.prim.lambda.closure]/13: a closure type's copy assignment
       operator and default constructor are deleted (a lambda-capture) */
    bool closure_assignment_deleted : 1 = false;
    /* a class with an operator== that is defaulted, a member or a friend,
       taking references or taking values
       (__is_trivially_equality_comparable) */
    bool defaulted_equality_by_reference : 1 = false;
    bool defaulted_equality_by_value : 1 = false;
    /* a function (the first of its overloads) a using-declaration names
       ([namespace.udecl]/11) */
    bool named_by_using : 1 = false;
    /* a base class subobject ([intro.object]/2): an unnamed non-static
       member of the derived class (enclosing) whose type is the base
       class, with its offset and access ([class.access.base]/1); one that
       is not empty is also among the class's non-static data members
       (field) */
    bool base_subobject : 1 = false;
    /* a base subobject of a class template's specialization whose
       base-specifier depends on a template-parameter: [temp.dep]/3, its
       class's members are not found by unqualified lookup */
    bool dependent_base : 1 = false;
    /* a class (a class template's pattern or specialization) with a
       template friend class that is a member of a dependent type
       ([temp.friend]/4): clang does not check access to its members
       (-Wunsupported-friend, "turning off access control") */
    bool access_unchecked : 1 = false;
    /* an allocation or deallocation function whose declaration had an
       error clang recovers from ([basic.stc.dynamic.allocation]/1): clang
       marks it invalid, and new and delete expressions skip it */
    bool invalid_allocation : 1 = false;
    /* a non-static data member with the packed attribute: aligned to 1
       before its aligned attribute ([ext:gnu_attributes]) */
    bool packed : 1 = false;
    /* a function: [dcl.fct.def.delete]/1 a deleted function */
    bool deleted : 1 = false;
    /* a function's default arguments (default_arguments) are not known: a
       declaration's were not analysed,
       or it is in another scope than the first ([dcl.fct.default]/4: "For
       non-template functions, default arguments can be added in later
       declarations of a function that appear within the same scope.
       Declarations that appear in different scopes have completely distinct
       sets of default arguments.") */
    bool unknown_defaults : 1 = false;
    /* ... a member of an implicit instantiation whose default arguments
       were ill-formed for the class's arguments ([temp.inst]/3): a use of
       them is an error, not a construct without rules */
    bool defaults_ill_formed : 1 = false;
    /* ... a function whose declaration's default arguments had an error
       (pr20055_f(int y = UNDEFINED)): a call that needs them is a
       follow-on of that error, which clang does not report */
    bool defaults_in_error : 1 = false;
    /* a variable whose initializer was ill-formed (its placeholder type
       perhaps left undeduced, its value unknown): a use of it that needs
       them is a follow-on of that error, which clang does not report */
    bool initializer_in_error : 1 = false;
    /* a class: one of its member declarations was ill-formed, so it lacks
       that member (clang marks it invalid and judges no initialization
       of it) */
    bool member_ill_formed : 1 = false;
    /* a function: [over.oper]/1 an operator function, and the operator
       it implements (its name is operator_name's) */
    bool operator_function : 1 = false;
    /* ... or a conversion function ([class.conv.fct]): its name is
       conversion_function_name's, shared by all; explicit_ when declared
       explicit ([class.conv.fct]/2) */
    bool conversion_function : 1 = false, explicit_ : 1 = false;
    /* [dcl.fct.spec]/2: a constructor template's explicit(condition) whose
       condition is value-dependent: decided per specialization, so unknown
       on the template itself */
    bool explicit_dependent : 1 = false;
    /* a non-static data member that is a bit-field ([class.bit]): its
       width and the offset of its first bit in the class (offset is the
       byte that bit is in); an unnamed one (name 0) is in the layout but
       not a member ([class.bit]/2) */
    bool bit_field : 1 = false;
    /* a non-static data member declared [[no_unique_address]]
       ([dcl.attr.nouniqueaddr]): potentially-overlapping
       ([intro.object]/7), laid out by [abi:class-types] II as clang does */
    bool no_unique_address : 1 = false;
    /* a class: [impl.clang] a declaration's class-head has the
       trivial_abi attribute; and the attribute applies to the class
       (trivial_abi_applied), which clang then passes in registers */
    bool trivial_abi_attribute : 1 = false;
    bool trivial_abi : 1 = false;
    /* a class: a union ([class.union]/1: "A union is a class defined
       with the class-key union") */
    bool union_ : 1 = false;
    /* [dcl.link]/1: a function or variable with C language linkage,
       whose name is its symbol */
    bool c_language_linkage : 1 = false;
    /* a variable or function internal only because its type is or is
       made of a class or enumeration without external linkage (an unnamed
       class, [basic.link]/4.3; one of an unnamed namespace): [impl.clang]
       its symbol is local, and mangled as an external name's is, without
       L */
    bool unnamed_type_linkage : 1 = false;
    /* a special member function declared implicitly ([class.default.ctor]/1,
       [class.copy.ctor]/6, [class.dtor]/4) */
    bool implicit : 1 = false;
    /* a defaulted comparison operator function without a noexcept-specifier
       that compares scalars only: it is not potentially-throwing */
    bool compares_scalars : 1 = false;
    /* a class: a using-declarator names the constructors of one of its
       bases ([namespace.udecl]/3), whose constructors it inherits at its
       closing }; no aggregate ([dcl.init.aggr]/1.1) */
    bool inherits_constructors : 1 = false;
    /* a non-static member function: [class.virtual]/2 a virtual function
       (declared virtual, or overriding one), pure ([class.abstract]/2),
       and its slot in the virtual table of its class (the index of its
       function pointer after the offset to top and the RTTI pointer,
       [abi:vtable-components]) */
    bool virtual_ : 1 = false, pure : 1 = false, final_function : 1 = false;
    /* a base class subobject that is a virtual base ([class.mi]/4): a
       direct one (its base-specifier has virtual) in class_bases, or one
       of a class's virtual bases, direct or indirect
       (semantic_analysis::class_virtual_bases), whose offset is its
       offset in a complete object of the class; neither is a member */
    bool virtual_base : 1 = false;
    /* a function declared with a return type that has a placeholder
       ([dcl.spec.auto]/3), deduced or not */
    bool placeholder_return : 1 = false;
    /* [basic.stc.auto]: a variable of automatic storage duration */
    bool automatic_variable() const
    {
        return kind == Kind::Variable && automatic;
    }
};

} // namespace cplusplus

#include "frontend/cplusplus/sema/declared-type.h"
#include "frontend/cplusplus/sema/field-type.h"

namespace cplusplus
{

/* its copies share their details (entity_details_pointer); its bytes move */
template <> inline constexpr bool relocatable_record<Entity> = true;

/* [class.virtual], [abi:vtable-components]: what a dynamic class adds to
   its entity: its primary base (a base class subobject entity sharing the
   virtual table pointer at offset 0, [abi:class-types] I; 0: the class
   allocates the pointer itself), its virtual functions' final overriders
   by slot (semantic_analysis::vtable_slots[first_slot .. first_slot +
   slot_count)), whether it is abstract ([class.abstract]/2) and its key
   function ([abi:vague-vtable]: the first non-pure virtual function not
   inline at the closing }, 0 if none) */
struct DynamicClass {
    EntityIndex primary_base = 0;
    /* [abi:class-types] I: the primary base is a virtual base (a nearly
       empty one), which shares the class's virtual table pointer; the
       lowering has no rules for it yet */
    bool primary_is_virtual = false;
    uint32_t first_slot = 0, slot_count = 0;
    bool abstract = false;
    EntityIndex key_function = 0;
    /* [abi:vtable-general]: the virtual table group, the primary virtual
       table (semantic_analysis::vtable_groups[first_group], whose slots are
       first_slot .. first_slot + slot_count) and a secondary one per
       dynamic base class subobject that is not a primary base, in the
       order of [abi:vtable-construction] (each non-primary dynamic base's
       group, in declaration order) */
    uint32_t first_group = 0, group_count = 0;
    /* [class.dtor]/12: the deallocation function the deleting destructor
       of a virtual destructor calls, and whether it takes the size */
    EntityIndex deallocation = 0;
    bool deallocation_sized = false;
    /* [abi:vtable-components]: the virtual bases whose offsets the primary
       virtual table has, nearest the address point first
       (semantic_analysis::vbase_entries[first_vbase_entry ..
       first_vbase_entry + vbase_entry_count), classes): the primary
       base's, then the class's others in inheritance graph order */
    uint32_t first_vbase_entry = 0, vbase_entry_count = 0;
};

/* one declaration of an entity: the syntax node that declares it */
struct EntityDeclaration {
    SyntaxRef node = 0;
    /* the entity's next declaration, 0 at the last */
    DeclarationIndex next;
    /* the entity was defined before it */
    bool after_definition = false;
};

class Entities
{
  public:
    /* the entities declared with this name, in the order made: a record is
       an entity's index plus one, 0 ends them */
    uint32_t first_named(uint32_t name) const
    {
        by_name.update(records, [](const Entity &e) { return e.name; });
        return by_name.first(name);
    }
    uint32_t after_named(uint32_t record) const
    {
        return by_name.after(record);
    }
    Entities();
    Entities(const Entities &) = delete;
    Entities &operator=(const Entities &) = delete;

    EntityIndex make(Entity::Kind kind, uint32_t name, EntityIndex enclosing);
    /* the entity a name bound in a scope refers to, 0 if none: what a
       declaration in the scope finds of an earlier one
       ([basic.scope.declarative]/4).  A name is bound where its entity is
       declared (entity::enclosing), and an entity can be bound elsewhere
       too, perhaps under another name: by a using-declaration
       ([namespace.udecl]/1), as a namespace-alias ([namespace.alias]/2),
       by a block-scope declaration of a namespace's function or variable
       ([basic.link]/7), an unscoped enumerator in its enumeration
       ([dcl.enum]/11) */
    EntityIndex find(EntityIndex scope, uint32_t name) const;
    EntityIndex find_c_linkage(uint32_t name, Entity::Kind kind) const;
    /* e has C language linkage: the one way to say so, as find_c_linkage
       looks only among those */
    void give_c_linkage(EntityIndex e);
    void bind(EntityIndex scope, uint32_t name, EntityIndex e,
              bool by_using_declaration = false,
              Access using_access = Access::Public);
    void bind(sema::Scope scope, uint32_t name, sema::Declared e,
              bool by_using_declaration = false,
              Access using_access = Access::Public)
    {
        bind(EntityIndex(scope), name, EntityIndex(e), by_using_declaration,
             using_access);
    }
    /* [namespace.udecl]/1: a using-declaration binds the name to e in scope,
       in a class with the access of the declaration ([namespace.udecl]/19) */
    void bind_using(sema::Scope scope, uint32_t name, sema::Declared e,
                    Access using_access = Access::Public)
    {
        bind(scope, name, e, true, using_access);
    }
    /* whether the name is bound in the scope by a using-declaration
       ([namespace.udecl]) and not declared there */
    bool bound_by_using(EntityIndex scope, uint32_t name) const;
    /* if bound by a using-declaration in scope, sets access to the
       using-declaration's member access and returns true */
    bool bound_by_using_access(EntityIndex scope, uint32_t name,
                               Access &access) const;
    /* another declaration of the entity ([basic.link]/1: "A name ... can
       be introduced by declarations in more than one place) */
    void add_declaration(EntityIndex e, SyntaxRef node,
                         bool after_definition = false);
    /* changes when a name that is no class member is declared or a class is
       complete: what a later use's lookups or constraints may find anew */
    uint32_t visible_changes = 0;

    /* of a handle's entity; of none, the record of index 0 */
    template <class Handle>
        requires zero_is_none<Handle>
    Entity &operator[](const Optional<Handle> &h)
    {
        EntityIndex e;
        if (h)
            e = h.value();
        return (*this)[e];
    }
    template <class Handle>
        requires zero_is_none<Handle>
    const Entity &operator[](const Optional<Handle> &h) const
    {
        EntityIndex e;
        if (h)
            e = h.value();
        return (*this)[e];
    }
    Entity &operator[](EntityIndex e)
    {
        uint32_t idx = e.index();
        if (frozen_entities && idx < frozen_entities) [[unlikely]]
            return edit_frozen(e);
        return records[e];
    }
    const Entity &operator[](EntityIndex e) const
    {
        uint32_t idx = e.index();
        if (frozen_entities && idx < frozen_entities) {
            uint32_t pg = idx >> 6;
            if (pg < overlay_page.size() && overlay_page[pg]) [[unlikely]] {
                uint32_t slot =
                    overlay_slots[(overlay_page[pg] - 1) * 64 + (idx & 63)];
                if (slot)
                    return overlay_entities[slot - 1];
            }
        }
        return records[e];
    }
    const EntityDeclaration &declaration(DeclarationIndex d) const
    {
        return declarations[d.index()];
    }
    uint32_t size() const
    {
        return records.size();
    }
    /* OPTIMIZATION: whether a walk over every entity for those of explicit
       instantiation definitions can find one */
    bool has_explicit_definitions() const
    {
        return explicit_definitions;
    }

    /* e's details for writing (entities::set when only one member changes) */
    EntityDetails &edit(Entity &e)
    {
        return e.rest.write(detail_records);
    }
    /* e.*member = value, which makes no details (and no copy of shared
       ones) where the member already has the value, a default for most */
    template <typename T>
    void set(Entity &e, T EntityDetails::*member,
             const typename MemberValue<T>::type &assigned)
    {
        if constexpr (std::is_same_v<T, EntityDetails::InstantiationKind>)
            if (assigned == EntityDetails::InstantiationKind::Definition)
                explicit_definitions = true;
        if (!(e.details().*member == assigned))
            edit(e).*member = assigned;
    }

    /* mark every EntityDetails record as shared before freezing/protecting
       detail_records read-only, so EntityDetailsPointer::share() performs
       zero writes on frozen storage */
    void freeze_details(bool protect = false)
    {
        for (EntityDetails &d : detail_records)
            d.shared = true;
        frozen_declarations = declarations.size();
        frozen_entities = records.size();
        if (protect) {
            detail_records.protect_read_only();
            declarations.protect_read_only();
            records.protect_read_only();
        }
    }
    void share_from(const Entities &base)
    {
        detail_records.share_base(base.detail_records);
        records.share_base(base.records);
        declarations.share_base(base.declarations);
        /* the base's bindings are read where they are (a unit's bind of the
           same name in the same scope is found before them) */
        inherited = base.slots;
        slots.clear();
        slots.resize(64);
        for (Binding &slot : slots)
            slot = Binding();
        used = 0;
        scopes_by_name.clone_from(base.scopes_by_name);
        c_linkage.clone_from(base.c_linkage);
        explicit_definitions = base.explicit_definitions;
        /* the lazy indexes, so that a unit does not rebuild them */
        by_name.clone_from(base.by_name);
        c_linkage_by_name.clone_from(base.c_linkage_by_name);
        visible_changes = base.visible_changes;
        frozen_declarations = base.declarations.size();
        frozen_entities = base.records.size();
    }
    /* whether e is a shared prefix's record that this unit has not copied:
       as the prefix left it */
    bool unchanged_in_base(EntityIndex e) const
    {
        uint32_t idx = e.index();
        if (idx >= frozen_entities)
            return false;
        uint32_t pg = idx >> 6;
        return pg >= overlay_page.size() || !overlay_page[pg] ||
               !overlay_slots[(overlay_page[pg] - 1) * 64 + (idx & 63)];
    }
    uint32_t frozen_entity_count() const
    {
        return frozen_entities;
    }
    uint32_t mutated_entity_count() const
    {
        return overlay_entities.size();
    }

  private:
    Entity &edit_frozen(EntityIndex e)
    {
        uint32_t idx = e.index();
        uint32_t pg = idx >> 6;
        if (pg >= overlay_page.size())
            overlay_page.resize_zeroed(pg + 1);
        uint32_t page = overlay_page[pg];
        if (!page) {
            page = overlay_slots.size() / 64 + 1;
            overlay_slots.resize_zeroed(overlay_slots.size() + 64);
            overlay_page[pg] = page;
        }
        uint32_t &slot = overlay_slots[(page - 1) * 64 + (idx & 63)];
        if (!slot) {
            overlay_entities.append(records[e]);
            slot = overlay_entities.size();
        }
        return overlay_entities[slot - 1];
    }
    uint32_t frozen_declarations = 0;
    uint32_t frozen_entities = 0;
    OwnedArray<uint32_t> overlay_page;
    OwnedArray<uint32_t> overlay_slots;
    StableArray<Entity> overlay_entities;
    /* made before records, which refer into it */
    StableArray<EntityDetails> detail_records;
    StableArray<Entity, EntityIndex> records;
    StableArray<EntityDeclaration> declarations;
    /* the names bound in scopes: open addressing over (scope, name); an
       empty slot has entity 0 */
    struct Binding {
        EntityIndex scope = 0;
        uint32_t name = 0;
        EntityIndex entity = 0;
        bool by_using_declaration = false;
        Access using_access = Access::Public;
    };
    OwnedArray<Binding> slots;
    size_t used = 0;
    /* a prefix's table, never written */
    Optional<const OwnedArray<Binding> &> inherited;
    /* some entity was explicitly instantiated by a definition */
    bool explicit_definitions = false;
    /* what the name is bound to in the scope, none if nothing */
    Optional<const Binding &> binding(EntityIndex scope, uint32_t name) const;
    /* OPTIMIZATION: per name, a bit for each scope index modulo 64 it is
       bound in; most lookups pass scopes that do not bind the name, which
       this answers without hashing */
    OwnedArray<uint64_t> scopes_by_name;
    void grow();
    /* the entities with C language linkage, chained by name */
    OwnedArray<EntityIndex> c_linkage;
    /* every entity by its own name, which never changes */
    mutable RecordChains by_name;
    mutable RecordChains c_linkage_by_name;
};

/*
 * The entities a class's or a function's links lead to, as ranges for a
 * range-based for (Class::members,
 * constructors_of, overloads_of).  Each kind is a type of its own, so a
 * range of members is not taken for one of bases.  An element is read
 * from the table when the loop reaches it, not copied when it starts: a
 * body that makes entities, which appends to the index arrays, keeps its
 * range.  The count of a run and the first element of a chain are read
 * once, as an index loop that kept them in a local did.
 */

/* the stepping rules: a run reads an index array at first, first + 1, ...;
   a chain starts at an entity and follows Link::next until 0 (the next one
   is read when the loop moves on, so a body may change the link of the
   entity it is at: it is not followed in the old chain) */
struct RunSteps {
    using Source = OwnedArray<EntityIndex>;
    using Position = uint32_t;
    static EntityIndex value(const Source &a, Position at)
    {
        return a[at];
    }
    static Position step(const Source &, Position at)
    {
        return at + 1;
    }
};
template <typename Link> struct ChainSteps {
    using Source = Entities;
    using Position = EntityIndex;
    static EntityIndex value(const Source &, Position at)
    {
        return at;
    }
    static Position step(const Source &t, Position at)
    {
        return Link::next(t[at]);
    }
};

/* a std::forward_iterator over a table, one position wide */
template <typename Steps> class EntityIterator
{
  public:
    /* the names std::forward_iterator reads */
    // NOLINTBEGIN(readability-identifier-naming)
    using value_type = decltype(Steps::value(
        std::declval<const typename Steps::Source &>(), {}));
    using difference_type = std::ptrdiff_t;
    using iterator_concept = std::forward_iterator_tag;
    // NOLINTEND(readability-identifier-naming)
    /* (a forward iterator is default constructible: singular, no source) */
    EntityIterator() = default;
    EntityIterator(const typename Steps::Source &s, typename Steps::Position p)
        : source(s), at(p)
    {
    }
    value_type operator*() const
    {
        return Steps::value(*source, at);
    }
    EntityIterator &operator++()
    {
        at = Steps::step(*source, at);
        return *this;
    }
    EntityIterator operator++(int)
    {
        EntityIterator old = *this;
        ++*this;
        return old;
    }
    bool operator==(const EntityIterator &other) const
    {
        return at == other.at;
    }

  private:
    Optional<const typename Steps::Source &> source;
    typename Steps::Position at{};
};

template <typename Steps> class EntityRange
{
  public:
    EntityRange(const typename Steps::Source &s, typename Steps::Position from,
                typename Steps::Position to)
        : source(&s), from_at(from), to_at(to)
    {
    }
    EntityIterator<Steps> begin() const
    {
        return {*source, from_at};
    }
    EntityIterator<Steps> end() const
    {
        return {*source, to_at};
    }
    uint32_t size() const
        requires std::derived_from<Steps, RunSteps>
    {
        return to_at - from_at;
    }
    bool empty() const
    {
        return from_at == to_at;
    }

  private:
    const typename Steps::Source *source;
    typename Steps::Position from_at, to_at;
};

/* the links the chains follow */
struct ConstructorLink {
    static EntityIndex next(const Entity &e)
    {
        return e.details().next_constructor;
    }
};
struct OverloadLink {
    static EntityIndex next(const Entity &e)
    {
        return e.details().next_overload;
    }
};
using MemberRun = EntityRange<sema::MemberSteps>;
using BaseRun = EntityRange<sema::BaseSteps>;
using ConstructorChain = EntityRange<sema::ConstructorSteps>;
/* the overloads of a name: each a function or a function template */
struct OverloadSteps {
    using Source = Entities;
    using Position = EntityIndex;
    static sema::Declared value(const Source &, Position at);
    static Position step(const Source &t, Position at)
    {
        return OverloadLink::next(t[at]);
    }
};
using OverloadChain = EntityRange<OverloadSteps>;
static_assert(std::forward_iterator<EntityIterator<RunSteps>>);

/* ---- analysis ----------------------------------------------------------- */

/* what analysis concluded about one declaration of the translation unit */
enum class [[nodiscard]] AnalysisResult : uint8_t {
    /* its rules are written, and it meets them */
    WellFormed,
    /* [intro.compliance]/2.2: it "contains a violation of [a] diagnosable
       rule": a diagnostic was issued */
    IllFormed,
    /* rules it needs are not written yet: nothing is concluded */
    Unsupported,
    /* the parser's: it has an erroneous node, or one kept as tokens */
    NotParsed,
};
template <>
inline constexpr size_t enum_count<AnalysisResult> =
    std::to_underlying(AnalysisResult::NotParsed) + 1;
const char *analysis_result_name(AnalysisResult result);

/*
 * The early return of an analysis: a step that is not well formed is the
 * function's conclusion.
 *
 *     VTRY(r, expression(e, m));       analysis_result r = ...; return r unless well_formed
 *     VTRY_SET(r, operand_value(n, m)); r = ...; the same, for an r already declared
 *
 * Statements, not expressions: they are written on a line of their own.
 * VTRY_SET is one statement (do/while), so it may follow an unbraced `if`;
 * VTRY declares its name in the enclosing scope and cannot be wrapped, so
 * it never follows one (a declaration is not a substatement anyway).
 */
#define VTRY(name, ...)                                                        \
    AnalysisResult name = (__VA_ARGS__);                                       \
    if (name != AnalysisResult::WellFormed)                                    \
    return name
#define VTRY_SET(name, ...)                                                    \
    do {                                                                       \
        name = (__VA_ARGS__);                                                  \
        if (name != AnalysisResult::WellFormed)                                \
            return name;                                                       \
    } while (0)

/*
 * Analysed<T>: what an analysis concludes, a T where it is well formed,
 * else its analysis_result, so that a result is returned rather than
 * written through an out-parameter, and the T of an analysis that failed
 * cannot be read: value() of one is a bug the ASan build checks (VBUG), as
 * optional's.  A function returning one returns its T, or an
 * analysis_result that is not well_formed (VTRY's early return converts).
 *
 *     VTRY_VALUE(t, type_id(n));       T t = the value, or return the result
 *     r = type_id(n).into(t);          the result; t = the value if well formed
 */
template <typename T> class Analysed
{
  public:
    Analysed(T v) : stored(v)
    {
    }
    Analysed(AnalysisResult r) : conclusion(r)
    {
        if (r == AnalysisResult::WellFormed) [[unlikely]]
            VBUG("Analysed<T> well formed without a value");
    }
    AnalysisResult result() const
    {
        return conclusion;
    }
    const T &value() const
    {
        if (conclusion != AnalysisResult::WellFormed) [[unlikely]]
            VBUG("value() of an analysis that is not well formed");
        return stored;
    }
    /* the result, and out = the T where it is well formed (else out is
       left as it was) */
    AnalysisResult into(T &out) const
    {
        if (conclusion == AnalysisResult::WellFormed)
            out = stored;
        return conclusion;
    }

  private:
    T stored{};
    AnalysisResult conclusion = AnalysisResult::WellFormed;
};
#define VTRY_VALUE(name, ...)                                                  \
    auto name##_analysed = (__VA_ARGS__);                                      \
    if (name##_analysed.result() != AnalysisResult::WellFormed)                \
        return name##_analysed.result();                                       \
    auto name = name##_analysed.value()

/* the conclusion about a construct of two parts: ill-formed if either is,
   else unsupported if either is */
inline AnalysisResult worse(AnalysisResult a, AnalysisResult b)
{
    if (a == AnalysisResult::IllFormed || b == AnalysisResult::IllFormed)
        return AnalysisResult::IllFormed;
    if (a == AnalysisResult::NotParsed || b == AnalysisResult::NotParsed)
        return AnalysisResult::NotParsed;
    if (a == AnalysisResult::Unsupported || b == AnalysisResult::Unsupported)
        return AnalysisResult::Unsupported;
    return AnalysisResult::WellFormed;
}

/* a construct analysis has no rules for yet */
/* where in vcc's source a function was called from: its default argument's
   std::source_location and port::caller_function are the caller's */
struct CallSite {
    const char *file;
    unsigned line;
    const char *function;
    explicit CallSite(
        const char *fn = port::caller_function(),
        std::source_location where = std::source_location::current())
        : file(where.file_name()), line(where.line()), function(fn)
    {
    }
};

/* counts an analysed declaration of an allocation function at its scope's
   end, unless its checks counted it */
struct AnalysedAllocation {
    uint32_t &count;
    uint32_t before;
    bool applies;
    AnalysedAllocation(uint32_t &c, bool a) : count(c), before(c), applies(a)
    {
    }
    AnalysedAllocation(const AnalysedAllocation &) = delete;
    AnalysedAllocation &operator=(const AnalysedAllocation &) = delete;
    ~AnalysedAllocation()
    {
        if (applies && count == before)
            count++;
    }
};

struct UnsupportedConstruct {
    SyntaxRef node = 0;
    /* the subclause whose rules are missing, without brackets */
    const char *subclause = "";
    /* the check in vcc that refused it: its source file, line and
       function (not_supported's call site) */
    const char *file = "";
    uint32_t line = 0;
    const char *function = "";
    /* the form of the construct that has no rules yet (a builtin's name
       and what about its call), "" if the subclause says enough */
    const char *detail = "";
    /* a name refused because a declaration not analysed declares it:
       that declaration (-fcxx-dump=unsupported's held= field, its first
       token's place, which a failure report follows), 0 if none */
    SyntaxRef holder = 0;
    /* the holder is a declaration in error (ill-formed, or a syntax error
       reported and nothing unparsed): the refusal follows that error */
    bool follows_error = false;
    /* that holder is an ill-formed member of the specialization being
       instantiated (ill_formed_instantiated_members) */
    bool follows_ill_formed_member = false;
    /* refused inside an instantiation in a construct that named a
       template argument (semantic_analysis::argument_named) */
    bool argument_dependent = false;
};

struct AnalysedDeclaration {
    SyntaxRef node = 0;
    AnalysisResult result = AnalysisResult::Unsupported;
    /* result unsupported: the first reason, an index into
       semantic_analysis::unsupported */
    uint32_t first_unsupported = 0;
    /* whether the analysis recorded a reason (first_unsupported is one) */
    bool has_unsupported = false;
    /* an error clang recovers from was reported while it was analysed
       (semantic_analysis::recovered_error_at): the declaration goes on,
       declares what it declares, and is judged ill-formed at its end */
    bool recovered = false;
    /* a specialization it required has a definition refused for a name
       not visible from the template's definition ([temp.dep]):
       unsupported at its end, that refusal the first (an index into
       semantic_analysis::unsupported) */
    bool refused_instantiation = false;
    uint32_t refused_at = 0;
    /* a specialization's template-id declarator without template<>
       ([temp.expl.spec]/1): ill-formed, it declares no name of its own */
    bool specialization_without_head = false;
};

/* a name a declaration declared, with the type analysis gave it: what
   -fcxx-dump=declaration-claims has clang check */
struct DeclaredName {
    SyntaxRef declaration = 0;
    /* the declaration of the translation unit it is in
       (analysed_declaration::node), and the entity it declared */
    SyntaxRef outermost = 0;
    Optional<sema::Declared> entity;
    TokenIndex id = 0;
    Entity::Kind kind = Entity::Kind::None;
    QualifiedType type;
    /* whether a claim can be placed just after the declaration: not for a
       declaration in a condition or init-statement */
    bool claimable = true;
};

/* ---- values of constant expressions (constant-expression.cpp) ---- */

/* an integral constant expression's value and the integer type it has */
struct IntegralConstant {
    common::Int128 value = 0;
    FundamentalType type = FundamentalType::Int;
};

struct ConstantValue {
    /* [expr.const]/11: the value a constant expression's evaluation gives, as
       the evaluator of the semantic tree (expression/constant-evaluation.cpp)
       computes it.  Only integer and double are filled today; the other kinds
       are the shapes [basic.types] objects have, which the evaluator answers
       unsupported ([expr.const]) for until it models them. */
    enum class Kind : uint8_t {
        None,
        /* [basic.fundamental]/11, up to 128 bits */
        Integer,
        /* [basic.fundamental]/12: float and double as binary64, a long
           double a double holds too; LongDouble: the others, `integer` their
           binary128 bits (softfloat.h) rounded to x87's or binary128's
           precision */
        Floating,
        LongDouble,
        /* [basic.compound]/3: a null pointer value, or an object's address
           and an offset in it: offset bytes, the object found through its
       serial (stamp); designator stays none */
        Pointer,
        /* a glvalue: the object it designates, as pointer */
        Lvalue,
        /* [dcl.array]: elements, [class.mem]: members, [class.union]: the
           active member: values in constant_evaluation::elements */
        Array,
        ClassObject,
        UnionObject,
        /* [basic.compound]/1.8: a pointer to a member: designator is the
           member, none for the null member pointer value */
        MemberPointer,
    };

    /* (first, and the one-byte members last: 64 bytes, not 96) */
    common::UInt128 integer = 0;
    double floating = 0;
    /* pointer and lvalue: the byte offset in the object designated.
       designator: the class of a class_object or union_object, the member
       (a field or a function) of a member_pointer, none for the null member
       pointer value; no other kind sets it */
    uint64_t offset = 0;
    Optional<sema::Declared> designator;
    /* array, class_object, union_object: the values of the elements or
       members are elements[first .. first + count); union_object: count 1,
       member the active member, first its slot among those of all the
       members, elements[base .. base + extent) */
    uint32_t first = 0, count = 0;
    Optional<sema::Field> member;
    /* pointer to an element of an array ([basic.compound]/3, [expr.add]/4):
       the array's elements are elements[base .. base + extent), offset the
       index of the element pointed to (extent: one past the last), first
       its place; extent 0: a pointer to one object */
    uint32_t base = 0, extent = 0;
    /* pointer to a single object: its serial (constant_evaluation::object),
       0: none kept */
    uint32_t stamp = 0;
    Kind kind = Kind::None;
    /* pointer into a string literal's array ([lex.string]/9) */
    bool literal = false;
    /* integer or floating: every lane of a vector has this value
       (splat_call_value) */
    bool splat = false;
    /* an element that is a union member's slot, or lay in one, while the
       member is not active ([class.union]/2): nothing is read from or
       stored in it through a pointer or reference */
    bool inactive = false;
};
static_assert(sizeof(ConstantValue) == 64);

/* [implimits]/2's quantities for constant evaluation, the bracketed
   numbers: "Recursive constexpr function invocations [512]",
   "Full-expressions evaluated within a core constant expression
   [1048576]" */

constexpr uint32_t constexpr_invocation_limit = 512;
constexpr uint32_t constant_full_expression_limit = 1048576;

/* [basic.fundamental]/2: the integer types; [basic.fundamental]/12: the
   floating-point types (_BitInt and _Float16 are neither here: analysis
   has no rules for them yet) */
bool fundamental_type_is_integral(FundamentalType t);
bool fundamental_type_is_floating(FundamentalType t);
/* [conv.integral]/3: "the unique value of the destination type that is
   congruent to the source integer modulo 2^N": as an expression_meaning
   keeps it, sign-extended for a signed type ([conv.bool] for bool) */
uint64_t integer_wrap(const ImplementationDefinedBehavior &behavior,
                      FundamentalType t, common::UInt128 v);
/* the same as the evaluator keeps it: all the bits of a 128-bit type */
common::UInt128 evaluated_integer(const ImplementationDefinedBehavior &behavior,
                                  FundamentalType t, common::UInt128 v);
/* whether the integer type t can represent v */
bool integer_holds(const ImplementationDefinedBehavior &behavior,
                   FundamentalType t, common::Int128 v);
/* whether the value v of the integer type t (wrapped to it) is what
   integer_wrap keeps: a 128-bit type's value only when it fits in 64 bits
   (an operation's result otherwise has no value analysis knows) */
bool integer_kept_exactly(const ImplementationDefinedBehavior &behavior,
                          FundamentalType t, common::UInt128 v);
/* the value an expression_meaning keeps for the integer type t */
common::Int128 integer_value(const ImplementationDefinedBehavior &behavior,
                             FundamentalType t, uint64_t kept);
/* the constness of an operation on operands of the given constnesses,
   before it is evaluated */
Constness combined_constness(Constness a, Constness b);
/* a floating-point value as an expression_meaning keeps it */
double floating_value(uint64_t kept);
bool floating_is_signaling_nan(uint64_t kept);
/* a double's value as binary128 bits, a signaling NaN kept signaling */
common::UInt128 floating_value_bits(double d);
uint32_t float_storage_bits(uint64_t kept);
uint64_t floating_kept(double v);
/* v rounded to _Float16's value (binary16, to nearest, ties to even) */
double half_rounded(double v);
uint32_t half_storage_bits(uint64_t kept);
uint64_t half_kept(uint32_t bits);
/* the least power of two that is n or more (1 for 0) */
uint64_t power_of_two_at_least(uint64_t n);
/* [bit.cast]/1 of a value as an expression_meaning keeps it, from one
   arithmetic type to another of the same size: false where analysis does
   not know the object representation (long double, 128-bit integers) or
   the result has no value of to (bool) */
bool bit_cast_kept(const ImplementationDefinedBehavior &behavior,
                   FundamentalType from, FundamentalType to, uint64_t kept,
                   uint64_t &result);
/* the operators of the arithmetic types on values as expression_meaning
   keeps them (expression/folding.cpp): constant with the value in out,
   not_constant where [expr.pre]/4 makes the operation undefined, unknown
   for what is not folded (long double, 128 bits, a pragma's rounding).
   fold_binary: operands converted to t, a shift's right operand of type
   right; fold_unary: + - ~ on an operand promoted to t, ! on a bool */
/* an integer operator (or ~, or a comparison, whose out is 0 or 1) in a
   type of any width up to 128 bits; q is a shift's count */
Constness fold_integer(const ImplementationDefinedBehavior &b,
                       PreprocessingOpOrPunc op, common::IntegerType type,
                       common::Int128 p, common::Int128 q, common::Int128 &out);
Constness fold_binary(const ImplementationDefinedBehavior &b,
                      SourceFiles::FloatingRoundingMode floating_point_pragma,
                      PreprocessingOpOrPunc op, FundamentalType t,
                      FundamentalType right, uint64_t x, uint64_t y,
                      uint64_t &out);
Constness fold_unary(const ImplementationDefinedBehavior &b,
                     PreprocessingOpOrPunc op, FundamentalType t, uint64_t x,
                     uint64_t &out);
/* the same on long double operands of a format wider than a double, as
   binary128 bits; boolean: a comparison (out 0 or 1) */
Constness
fold_long_double_binary(const ImplementationDefinedBehavior &b,
                        SourceFiles::FloatingRoundingMode floating_point_pragma,
                        PreprocessingOpOrPunc op, common::UInt128 p,
                        common::UInt128 q, common::UInt128 &out, bool &boolean);

/* the cv-qualifiers of a type, an array's those of its elements
   ([basic.type.qualifier]/3) */
Qualifiers cv_of(const Types &table, QualifiedType t);
/* whether the function types a and b have the same parameter-type-list
   ([dcl.fct]/4) */
bool same_parameters(const Types &table, TypeIndex a, TypeIndex b);
/* the function whose definition a block-scope entity is declared in, 0
   for an entity not in a function (abi/itanium/mangling/scopes.cpp) */
EntityIndex enclosing_function(const Entities &table, EntityIndex e);
/* the function a member of a local class (or of a class nested in one)
   is in (for a member function of a local class: the next function out),
   0 for any other entity (abi/itanium/mangling/scopes.cpp) */
EntityIndex next_enclosing_function(const Entities &table, EntityIndex f);
/* [impl.clang] (clang's VisibleNoLinkage): whether c, a local class or
   closure type (or a class nested in one), is named in other translation
   units: the outermost function it is in is inline or a template's
   specialization (abi/itanium/mangling/scopes.cpp) */
bool visible_local_class(const Entities &table, EntityIndex c);

/* [basic.lval]/1: "Every expression belongs to exactly one of the
   fundamental classifications in this taxonomy: lvalue, xvalue, or
   prvalue." */
enum class ValueCategory : uint8_t { Prvalue, Lvalue, Xvalue };

/* what analysis found an expression to be ([expr.pre]/1: "An expression
   is a sequence of operators and operands that specifies a computation") */
struct ExpressionMeaning {
    /* [expr.type]/1: never a reference type */
    QualifiedType type;
    ValueCategory category = ValueCategory::Prvalue;
    /* a prvalue: whether it is a constant expression and its value: an
       integral value sign- or zero-extended to 64 bits, or a float or
       double value as binary64 bits.  A glvalue: whether evaluating it
       (not reading the object) is constant */
    Constness evaluation = Constness::Unknown;
    uint64_t value = 0;
    /* [conv.ptr]/1: an integer literal with value zero */
    bool zero_literal = false;
    /* a string-literal, perhaps parenthesized ([dcl.init.string]) */
    TokenIndex string_literal = 0;
    /* an id-expression, perhaps parenthesized: the variable or function */
    Optional<sema::Declared> entity;
    /* an id-expression naming a structured binding: the binding (decltype
       of it is the referenced type, [dcl.type.decltype]/1.1) */
    Optional<sema::Declared> binding;
    /* a floating-point operand or a comma operator inside: not an integral
       constant expression before C++11 (C++03 [expr.const]/1) */
    bool beyond_integral_constant = false;
    /* a glvalue that designates a bit-field ([class.bit]), or the value
       read from one: its width (0: not a bit-field), for [conv.prom]/5 */
    uint16_t bit_field_width = 0;
    /* [ext:gnu_vector_size] a lane of a vector rvalue: an xvalue to
       decltype ([dcl.type.decltype]/1), as clang has it, of the cv of the
       vector.  category is prvalue: a lane is no object a reference binds
       (clang reads it first), so every other use reads it */
    bool xvalue_lane = false;
    /* [ext:clang_matrix_type] m[i] of a matrix m: the row, which only a
       second subscript takes (type is the matrix's) */
    bool matrix_row = false;
    Qualifiers xvalue_lane_cv;
    /* the expression in the semantic tree, with the conversions applied to
       it so far: 0 while it has none */
    SemanticIndex node;
    /* [over.over]/1: the name of an overload set or of function templates
       as an operand, not yet resolved (it names no one function): the
       token of the name; node is 0, and the operand is analysed for the
       type of the parameter it is passed to (call_with) */
    TokenIndex overload_name = 0;
    /* [temp.deduct.call]/1: a braced-init-list argument whose elements are
       known: braced_count of them, from braced_elements[braced_first] on
       (braced_known); otherwise it deduces nothing */
    bool braced_known = false;
    uint32_t braced_first = 0;
    uint32_t braced_count = 0;
};

/* ---- the semantic tree (sema/semantic-tree.cpp) ---- */

/* [dcl.fct.def.general]/8, [ext:clang_predefined_names]: which name */
enum class PredefinedNameForm : uint8_t { Func, Function, Pretty, RawLiteral };

/* [ext:clang_source_location]: the value a source_location node has */
enum class SourceLocationBuiltin : uint8_t {
    File,     /* __builtin_FILE: the presumed file name */
    FileName, /* __builtin_FILE_NAME: its last component */
    Function, /* __builtin_FUNCTION: the function's name, "" outside one */
    Line,     /* __builtin_LINE */
    Column,   /* __builtin_COLUMN */
    Object, /* __builtin_source_location: const std::source_location::__impl * */
    /* the object of a constant value: its place is the one it was made at,
       not a default argument's call site */
    PlacedObject,
};

/* [conv]: the standard conversions, and the explicit ones of [expr.cast]
   analysis has */
enum class ConversionKind : uint8_t {
    LvalueToRvalue,    /* [conv.lval] */
    ArrayToPointer,    /* [conv.array] */
    FunctionToPointer, /* [conv.func] */
    Integral,          /* [conv.integral], [conv.prom] */
    Floating,          /* [conv.double], [conv.fpprom] */
    FloatingIntegral,  /* [conv.fpint] */
    Boolean,           /* [conv.bool] */
    NullPointer,       /* [conv.ptr]/1: a null pointer constant to a pointer */
    Pointer,           /* [conv.ptr]/2, [conv.qual]: the same address */
    ToVoid,            /* [expr.static.cast]/6 */
    /* the explicit conversions of a cast ([expr.cast]/4) that are not
       implicit ones: */
    QualificationCast,    /* [expr.const.cast]/3: the same address */
    PointerCast,          /* [expr.static.cast]/13, [expr.reinterpret.cast]/6,
                            /7, /8: the same address, another type */
    DynamicCast,          /* [expr.dynamic.cast]: run-time __dynamic_cast */
    DynamicCastReference, /* the same for a reference's address:
                               std::bad_cast where it finds no object */
    /* [expr.typeid]/3: the std::type_info lvalue of the most derived
       object of the polymorphic glvalue a; std::bad_typeid from a null
       pointer's indirection.  No lowering yet */
    TypeIdentification,
    PointerToIntegral, /* [expr.reinterpret.cast]/4 */
    IntegralToPointer, /* [expr.reinterpret.cast]/5 */
    /* [conv.ptr]/3: a pointer to a derived class to a pointer to its base
       class subobject: b: the base subobject (entity::base_subobject); a
       null pointer stays one */
    DerivedToBase,
    /* [expr.static.cast]/11: a pointer to a base class subobject to a
       pointer to the derived class containing it: b: the base subobject;
       a null pointer stays one */
    BaseToDerived,
    /* [conv.mem]/1: a null pointer constant to the null member pointer
       value */
    NullMemberPointer,
    /* [conv.mem]/2: a pointer to member of a base class to a pointer to
       member of the derived class: value: the base's offset in it, added
       ([abi:data-member-pointers]); a null member pointer stays one */
    MemberPointerToDerived,
    /* [expr.static.cast]/12: the other way: value: the offset subtracted */
    MemberPointerToBase,
    /* [conv.qual]/3 of a pointer to member: the same value */
    MemberPointerQualification,
    /* [ext:clang_bit_cast] [bit.cast]/1: the operand's object
       representation as a value of another type of the same size */
    BitCast,
    /* [ext:clang_convertvector] each element of a vector converted to
       the element type of a vector type of as many elements */
    VectorConvert,
    /* [ext:gnu_vector_size] a cast between a vector and a vector or a
       scalar of the same size: the same bits */
    VectorCast,
    /* [ext:clang_ext_vector_type] a scalar of the element type in every
       lane */
    VectorSplat,
};

enum class IncrementKind : uint8_t {
    PreIncrement,
    PreDecrement,
    PostIncrement,
    PostDecrement,
};

class SemanticNode;
template <auto K> class SemanticView;
template <auto K> class SemanticEdit;

/* 4-aligned: an 8-aligned value would pad every node */
#pragma pack(push, 4)
class SemanticNode
{
  public:
    /*
     * The operations the standard describes, typed, with every implicit step
     * explicit: what lowering reads.  An expression
     * node has the type and value category analysis gave the expression; a
     * statement node none.
     */
    enum class Kind : uint8_t {
#define SEMANTIC_KIND(name, text) name,
#include "../../../frontend/cplusplus/sema/semantic-kinds.inc"
#undef SEMANTIC_KIND
        Count
    };

    Kind kind = Kind::None;
    uint8_t op = 0;
    ValueCategory category = ValueCategory::Prvalue;
    Constness evaluation = Constness::Unknown;
    QualifiedType type;
    /* the token the node is reported at */
    TokenIndex at = 0;

  private:
    /* read and changed through the views of their kind, which say what
       each holds (vtest --gen semantic-views): a list's first index and count
       are in c and d, a computation type in d */
    template <auto K> friend class SemanticView;
    template <auto K> friend class SemanticEdit;
    uint32_t a = 0, b = 0, c = 0, d = 0;

  public:
    uint64_t value = 0;

    /* the fields kind K has, by name (semantic-views.inc); the ASan build
       checks that this node is one */
    template <Kind K> SemanticView<K> as() const;
    /* ... and set_ the same fields, on a node being changed */
    template <Kind K> SemanticEdit<K> edit();

    /* for the code that makes a node of any kind: its four slots as they
       are, and the computation type */
    struct Slots {
        NodeSlot a, b, c, d;
    };
    void set_slots(Slots slots)
    {
        a = slots.a.bits;
        b = slots.b.bits;
        c = slots.c.bits;
        d = slots.d.bits;
    }
    /* (a node of no computation type keeps its d) */
    void set_computation(QualifiedType t)
    {
        if (t.bits)
            d = t.bits;
    }
    /* a list's place in a node of this kind */
    void set_list_range(uint32_t first, uint32_t count);
    /* (a bound member that turns out to be an entity keeps a alone) */
    void clear_b_and_c()
    {
        b = 0;
        c = 0;
    }

    /* a to d, 0 where the field holds no child node of this kind (the
       kinds with a view) */
    std::array<SemanticIndex, 4> children() const;
    /* for a walk over a node of any kind: its list (count 0 where the
       kind has none) */
    uint32_t list_first() const;
    uint32_t list_count() const;

    /* op by kind: a Conversion's conversion, an Increment's direction, an
       operator's token; the ASan build checks the kind where it is one */
    ConversionKind conversion() const
    {
        check_payload(kind == Kind::Conversion);
        return static_cast<ConversionKind>(op);
    }
    IncrementKind increment() const
    {
        check_payload(kind == Kind::Increment);
        return static_cast<IncrementKind>(op);
    }
    PreprocessingOpOrPunc operator_token() const
    {
        return static_cast<PreprocessingOpOrPunc>(op);
    }

    /* a and b hold a node, an entity or neither, by kind: an entity is
       read and written only through these, which the ASan build checks
       against the kind */
    EntityIndex entity_a() const
    {
        check_payload(holds_entity_a());
        return entity_index_in(a);
    }
    EntityIndex entity_b() const
    {
        check_payload(holds_entity_b());
        return entity_index_in(b);
    }
    /* the entity as a handle (defined with the handles, sema/class.h) */
    sema::Declared declared_a() const;
    sema::Declared declared_b() const;
    sema::Variable variable_a() const;
    sema::Function function_a() const;
    sema::Function function_b() const;
    sema::Field field_a() const;
    sema::Class class_a() const;
    sema::Class class_b() const;
    sema::Field field_b() const;
    /* the same where the slot may be empty (entity 0) or another kind */
    Optional<sema::Declared> declared_or_none_a() const;
    Optional<sema::Declared> declared_or_none_b() const;
    Optional<sema::Function> function_or_none_a() const;
    Optional<sema::Function> function_or_none_b() const;
    Optional<sema::Variable> variable_or_none_a() const;
    Optional<sema::Field> field_or_none_a() const;
    Optional<sema::Field> field_or_none_b() const;
    void set_entity_a(EntityIndex e)
    {
        check_payload(kind == Kind::None || holds_entity_a());
        a = e.index();
    }
    void set_entity_b(EntityIndex e)
    {
        check_payload(kind == Kind::None || holds_entity_b());
        b = e.index();
    }

  private:
    bool holds_entity_a() const
    {
        return kind == Kind::Entity || kind == Kind::DeclarationStatement ||
               kind == Kind::MemberPointer || kind == Kind::InitializerList;
    }
    bool holds_entity_b() const
    {
        return kind == Kind::Member || kind == Kind::BoundMemberFunction ||
               kind == Kind::Construct || kind == Kind::Destroy ||
               kind == Kind::VtablePointerStore ||
               kind == Kind::SourceLocation || kind == Kind::PredefinedName ||
               kind == Kind::DefaultArgument ||
               kind == Kind::DefaultMemberInitializer ||
               kind == Kind::Conversion;
    }
    static void check_payload(bool holds)
    {
        if (!holds) [[unlikely]]
            VBUG("semantic_node: not a field of this kind");
    }
};

#pragma pack(pop)
static_assert(sizeof(SemanticNode) == 36);

#include "semantic-views.inc"

template <SemanticNode::Kind K> inline SemanticView<K> SemanticNode::as() const
{
    check_payload(kind == K);
    return SemanticView<K>(*this);
}

template <SemanticNode::Kind K> inline SemanticEdit<K> SemanticNode::edit()
{
    check_payload(kind == K);
    return SemanticEdit<K>(*this);
}

inline uint32_t SemanticNode::list_first() const
{
    switch (semantic_list_place[static_cast<size_t>(kind)]) {
    case 1:
        return c;
    case 2:
        return static_cast<uint32_t>(value);
    default:
        return 0;
    }
}

inline uint32_t SemanticNode::list_count() const
{
    switch (semantic_list_place[static_cast<size_t>(kind)]) {
    case 1:
        return d;
    case 2:
        return static_cast<uint32_t>(value >> 32);
    default:
        return 0;
    }
}

inline void SemanticNode::set_list_range(uint32_t first, uint32_t count)
{
    uint8_t place = semantic_list_place[static_cast<size_t>(kind)];
    check_payload(place != 0);
    if (place == 1) {
        c = first;
        d = count;
    } else {
        value = static_cast<uint64_t>(count) << 32 | first;
    }
}

inline std::array<SemanticIndex, 4> SemanticNode::children() const
{
    static_assert(semantic_child_mask.size() ==
                  static_cast<size_t>(Kind::Count));
    uint8_t mask = semantic_child_mask[static_cast<size_t>(kind)];
    std::array<SemanticIndex, 4> out{};
    if (mask & 1)
        out[0] = SemanticIndex(a);
    if (mask & 2)
        out[1] = SemanticIndex(b);
    if (mask & 4)
        out[2] = SemanticIndex(c);
    if (mask & 8)
        out[3] = SemanticIndex(d);
    return out;
}

const char *semantic_kind_name(SemanticNode::Kind kind);

/* the operands only a few kinds have; value, when nonzero, in place of
   the meaning's */
struct NodeOperands {
    NodeSlot c, d;
    QualifiedType computation;
    uint64_t value = 0;
    /* a statement's, which has no op of its own */
    uint8_t op = 0;
};
/* (a default argument by address: no temporary in the recursive analysis'
   frames) */
inline constexpr NodeOperands no_node_operands{};

/* a list of the semantic tree that holds nodes (SemanticTree::nodes): its
   items as SemanticIndex */
class NodeList
{
  public:
    NodeList() = default;
    explicit NodeList(CheckedSpan<const uint32_t> items) : items(items)
    {
    }
    /* a std::forward_iterator over the list's nodes */
    class Iterator
    {
      public:
        /* the names std::forward_iterator reads */
        // NOLINTBEGIN(readability-identifier-naming)
        using value_type = SemanticIndex;
        using difference_type = std::ptrdiff_t;
        using iterator_concept = std::forward_iterator_tag;
        // NOLINTEND(readability-identifier-naming)
        Iterator() = default;
        explicit Iterator(const uint32_t *at) : at(at)
        {
        }
        SemanticIndex operator*() const
        {
            return SemanticIndex(*at);
        }
        Iterator &operator++()
        {
            at++;
            return *this;
        }
        Iterator operator++(int)
        {
            Iterator old = *this;
            at++;
            return old;
        }
        friend bool operator==(Iterator, Iterator) = default;

      private:
        const uint32_t *at{};
    };
    Iterator begin() const
    {
        return Iterator(items.begin());
    }
    Iterator end() const
    {
        return Iterator(items.end());
    }
    SemanticIndex operator[](size_t k) const
    {
        return SemanticIndex(items[k]);
    }
    uint32_t size() const
    {
        return items.size();
    }
    bool empty() const
    {
        return items.empty();
    }
    SemanticIndex back() const
    {
        return SemanticIndex(items[items.size() - 1]);
    }

  private:
    CheckedSpan<const uint32_t> items;
};

class SemanticTree
{
  public:
    SemanticTree();
    SemanticTree(const SemanticTree &) = delete;
    SemanticTree &operator=(const SemanticTree &) = delete;

    SemanticIndex add(const SemanticNode &n);
    /* a list of numbers, tokens or entity indexes: its first index */
    uint32_t list(CheckedSpan<const uint32_t> items);
    /* ... of nodes */
    uint32_t list(CheckedSpan<const SemanticIndex> nodes);
    /* the list of node n, the newest: the last step of making it */
    void set_list(SemanticIndex n, CheckedSpan<const uint32_t> items)
    {
        if (n.index() + 1 != records.size())
            VBUG("semantic_tree: a list set on a node made before");
        uint32_t first = records[n].list_first();
        if (!items.empty())
            first = list(items);
        records[n].set_list_range(first, items.size());
    }
    void set_list(SemanticIndex n, CheckedSpan<const SemanticIndex> items)
    {
        if (n.index() + 1 != records.size())
            VBUG("semantic_tree: a list set on a node made before");
        uint32_t first = records[n].list_first();
        if (!items.empty())
            first = list(items);
        records[n].set_list_range(first, items.size());
    }
    /* the one change of a node others already refer to: a use in a lambda's
       body, once the whole body says what it denotes (pending_uses) */
    void resolve_use(SemanticIndex n, const SemanticNode &resolved)
    {
        records[n] = resolved;
    }

    const SemanticNode &operator[](SemanticIndex n) const
    {
        return records[n];
    }
    /* the list that starts at first, or the rest of it from there */
    /* records are not written after add: node n with a change is another
       node, n itself when edit changes nothing */
    /* (out of line: the copy stays out of the recursive callers' frames) */
    template <typename Edit>
    VNOINLINE SemanticIndex with(SemanticIndex n, Edit edit)
    {
        SemanticNode changed = records[n];
        edit(changed);
        /* (by words: a memcmp of this size is a library call) */
        static_assert(sizeof changed % sizeof(uint32_t) == 0);
        uint32_t differing = 0;
        for (size_t i = 0; i < sizeof changed; i += sizeof(uint32_t)) {
            uint32_t before =
                vbytes_load_u32(static_cast<const char *>(
                                    static_cast<const void *>(&records[n])) +
                                i);
            uint32_t after = vbytes_load_u32(
                static_cast<const char *>(static_cast<const void *>(&changed)) +
                i);
            differing |= before ^ after;
        }
        if (!differing)
            return n;
        return add(changed);
    }
    CheckedSpan<const uint32_t> items(uint32_t first) const
    {
        if (!list_rest[first])
            return {};
        return {&lists[first], list_rest[first]};
    }
    void share_from(const SemanticTree &base)
    {
        records.clone_from(base.records);
        lists.share_base(base.lists);
        list_rest.clone_from(base.list_rest);
    }
    /* ... of a list of nodes */
    NodeList nodes(uint32_t first) const
    {
        return NodeList(items(first));
    }
    uint32_t size() const
    {
        return records.size();
    }
    /* n is a node of the tree (dumps and checks of a tree in part) */
    bool contains(SemanticIndex n) const
    {
        return n.index() < records.size();
    }

  private:
    /* stable: lowering holds references to nodes while constant
       evaluation adds more (an OwnedArray moved under them) */
    StableArray<SemanticNode, SemanticIndex> records;
    StableArray<uint32_t> lists;
    /* per element of lists: the elements from it to its list's end */
    OwnedArray<uint32_t> list_rest;
};

/* one expression analysis gave a type: what -fcxx-dump=type-claims has clang
   check */
struct AnalysedExpression {
    SyntaxElement at;
    SyntaxRef declaration = 0;
    ExpressionMeaning meaning;
    /* where a claim about it can be placed: just after this token (the
       statement of a block it is in), or after the declaration if 0; not
       at all if placeable is false (a name of a condition would be out of
       scope there) */
    TokenIndex place = 0;
    bool placeable = true;
};

/* [class.inhctor.init]/1: the initialization of a constructor inherited
   from class `base`'s constructor `constructor`: the base subobject by it,
   from the parameters `parameters` of the inheriting constructor */
struct InheritedCall;

/* [dcl.init.aggr]/3.1 and [ext:gnu_designated_initializers]: the designators
   of the clauses of a braced-init-list.  Clause i has the designators
   pool[of[i].first .. of[i].first + of[i].count): each a `designator` node
   (". identifier" or "[ constant-expression ]" or "[ first ... last ]") or,
   for GNU's obsolete "identifier :", the identifier token; none for a
   clause without a designation */
struct ClauseDesignation {
    uint32_t first = 0, count = 0;
};
struct DesignatedItem {
    /* the clause, and its designators from pool[chain_first] on */
    uint32_t clause = 0, chain_first = 0, chain_count = 0;
};
struct DesignationSet {
    OwnedArray<SyntaxElement> pool;
    OwnedArray<ClauseDesignation> of;
    /* whether any clause has a designation */
    bool any = false;
};

/* [ext:gnu_asm_statements] the characters of the ordinary string-literal at
   token t, escape sequences decoded, appended to out (ext/gnu/asm-statement.cpp) */
void gnu_asm_string_value(TokenStream &tokens, TokenIndex t, OwnedBuffer &out);

/* the first (last) of a node's elements, none if there are none: a
   one-element list, a declarator's inner declarator */
inline SyntaxElement first_element(SyntaxElements elements)
{
    for (SyntaxElement first : elements)
        return first;
    return {};
}
inline SyntaxElement last_element(SyntaxElements elements)
{
    SyntaxElement last;
    for (SyntaxElement each : elements)
        last = each;
    return last;
}

/* the names of a nested-name-specifier, outermost first, without its ::s;
   global when it begins with one */
struct QualifierSegments {
    OwnedArray<SyntaxElement> names;
    bool global = false;

    explicit QualifierSegments(SyntaxRef specifier)
    {
        bool first = true;
        for (SyntaxElement part : specifier.elements()) {
            if (!part.is(PreprocessingOpOrPunc::ColonColon))
                names.append(part);
            else if (first)
                global = true;
            first = false;
        }
    }
    /* one name and its ::, as written */
    bool single() const
    {
        return !global && names.size() == 1;
    }
};

/* the up to three parts a simple-declaration or function-definition has
   after its leading attributes (specifiers, declarator, ; or body; fewer
   without specifiers); count is how many there are in all */
struct DeclarationTail {
    SyntaxElement first, second, third;
    uint32_t count = 0;

    DeclarationTail(SyntaxRef declaration, uint32_t from)
    {
        for (SyntaxElement part : declaration.elements(from)) {
            count++;
            if (count == 1)
                first = part;
            else if (count == 2)
                second = part;
            else if (count == 3)
                third = part;
        }
    }
};

/* what follows the class-key of an elaborated-type-specifier, but for the
   attributes passed over: nested-name-specifier_opt, then identifier or
   simple-template-id, a `template` keyword kept apart.  Anything else is
   in others and refused */
struct ElaboratedParts {
    SyntaxElement qualifier, template_id, identifier, template_keyword;
    uint32_t count = 0, others = 0;

    explicit ElaboratedParts(SyntaxRef specifier,
                             SyntaxElement passed_over = {});
};

/* what follows the decl-specifier-seq of a member-declaration or
   function-definition: declarator virt-specifier-seq_opt, then a
   requires-clause_opt and the function-body, or the rest */
struct MemberTail {
    SyntaxElement declarator;
    SyntaxElement next, last; /* the first and last past the specifiers */
    uint32_t virt_count = 0, after = 0;
    bool override_ = false, final_ = false;

    /* a trailing requires-clause before the function-body */
    bool constrained() const
    {
        return after == 2 && next.is(SyntaxKind::RequiresClause) &&
               next.size() == 2;
    }
    SyntaxElement constraint() const
    {
        return next.requires_clause().clause().constraint();
    }
};

} // namespace cplusplus

#include "frontend/cplusplus/sema/declared-type.h"
#include "frontend/cplusplus/sema/scope-type.h"
#include "frontend/cplusplus/sema/class-type.h"
#include "frontend/cplusplus/sema/function-type.h"
#include "frontend/cplusplus/sema/template-name-type.h"
#include "frontend/cplusplus/sema/pair-type.h"
#include "frontend/cplusplus/sema/variable-type.h"
#include "frontend/cplusplus/sema/field-type.h"
#include "frontend/cplusplus/sema/compound-type.h"
#include "frontend/cplusplus/sema/enumerator-type.h"

namespace cplusplus
{

/* one virtual table of a group ([abi:vtable-general]): the offset of the
   subobject whose virtual table pointer points into it (its offset to
   top negated), and its function slots, vtable_slots[first_slot ..
   first_slot + slot_count); vtable_adjustments has, per slot, what a
   this-adjusting thunk adds to the subobject's address to call the
   overrider ([abi:thunks]: 0, the function itself) */
struct VtableGroup {
    uint64_t offset = 0;
    uint32_t first_slot = 0, slot_count = 0;
    /* the class whose primary virtual table this is (its vbase offsets
       are the table's, [abi:vtable-components]); when the subobject is
       in a virtual base, that base's class and the subobject's offset in
       it (offset is then in the complete object); whether the table is
       the virtual base's own primary one, which has vcall offsets */
    Optional<sema::Class> subobject_class, in_virtual_base;
    uint64_t offset_in_virtual = 0;
    bool virtual_primary = false;
};

} // namespace cplusplus

namespace cplusplus
{

/* an element of an aggregate class ([dcl.init.aggr]/1) */
struct AggregateClassElement {
    QualifiedType type;
    SyntaxRef default_initializer;
    /* the field: the data member, or a non-empty base's subobject */
    Optional<sema::Field> member;
    /* a base class with no field ([class.derived]/4) */
    bool empty_base = false;
};
class SemanticAnalysis
{
  public:
    /* the translation unit is a module unit (a module keyword among its
       tokens, found by module_keyword_seen) */
    bool module_keyword_found = false;
    /* [dcl.init.general]/15-16: the form of an initialization (clang's
       InitializationKind) */
    enum class InitForm : uint8_t { Copy, Direct, CopyList, DirectList };
    static bool is_direct(InitForm f)
    {
        return f == InitForm::Direct || f == InitForm::DirectList;
    }
    static bool is_list(InitForm f)
    {
        return f == InitForm::CopyList || f == InitForm::DirectList;
    }
    static InitForm initialization_form(bool direct, bool list)
    {
        static constexpr InitForm forms[2][2] = {
            {InitForm::Copy, InitForm::CopyList},
            {InitForm::Direct, InitForm::DirectList}};
        return forms[direct][list];
    }

    /* the special members a class can declare implicitly (clang's
       CXXSpecialMemberKind) */
    enum class ImplicitMember : uint8_t {
        DefaultConstructor,
        CopyConstructor,
        MoveConstructor,
        Destructor,
        CopyAssignment,
        MoveAssignment,
    };

    /* the attributes of a statement that have rules there ([stmt.pre]/1):
       statement_attribute_at's answer for an attribute-token */
    enum class StatementAttribute : uint8_t {
        Other,
        Likely,
        Unlikely,
        Fallthrough,
        CodeAlign,
        Assume,
        Musttail,
        /* clang's always_inline and noinline of the statement's calls */
        Inlining
    };

    /* what a condition on a call's arguments evaluates to: unknown where the
       evaluator cannot tell */
    enum class ConditionAnswer : uint8_t { Holds, Fails, Unknown };

    /* [expr.cast]/4: the casts that may perform an explicit conversion */
    enum class CastKind : uint8_t {
        Const = 1,       /* [expr.const.cast] */
        Static = 2,      /* [expr.static.cast] */
        Reinterpret = 4, /* [expr.reinterpret.cast] */
    };
    using CastKinds = Flags<CastKind>;
    /* the cast notation: each, and static_cast or reinterpret_cast followed
       by a const_cast */
    static constexpr CastKinds any_cast{CastKind::Const, CastKind::Static,
                                        CastKind::Reinterpret};

    /* the traits of one type-id: [meta.unary.cat], [meta.unary.comp],
       [meta.unary.prop]'s cv and sign questions, [meta.unary.prop.query]'s
       rank; clang's spellings */
    enum class UnaryTraitKind {
#define UNARY_TRAIT(kind, spelling) kind,
#include "../../../frontend/cplusplus/parser/ext/clang/unary-traits.inc"
#undef UNARY_TRAIT
    };

    /* an expression_statement's d: run only by the complete object
       constructor or destructor */
    static constexpr uint32_t complete_object_only = 1;
    SemanticAnalysis(const SyntaxTree &tree, TokenStream &tokens,
                     const Parser &p, DiagnosticConsumer &diagnostics);
    SemanticAnalysis(const SemanticAnalysis &) = delete;
    SemanticAnalysis &operator=(const SemanticAnalysis &) = delete;
    /* the per-subclause analyses read the rest of the analysis (as clang's
       SemaBase classes read Sema) */
    friend class sema::NameBinding;
    friend class sema::Enumeration;
    friend class sema::EnumerationDeclaration;
    friend class sema::EnumerationDefinition;
    friend class sema::EnumeratorDeclaration;
    friend class sema::Scope;
    friend class sema::Function;
    friend class sema::Class;
    friend struct sema::SubobjectSteps;
    friend struct sema::DataMemberSteps;
    friend struct sema::BaseClassSteps;

    /* [basic.link]: every declaration of the translation unit, in order */
    void translation_unit();
    /* translation_unit() in parts: begin, the top-level declarations in
       order, then end; tree_grew after the parser added to the tree */
    void begin_translation_unit();
    void analyse_declarations(const NodeIndex *first, size_t count);
    void end_translation_unit();
    /* HU3: share immutable prefix analysis state across worker threads */
    void share_from(const SemanticAnalysis &base);
    /* the entities and tokens before these are a shared prefix's (0: no
       prefix) */
    uint32_t prefix_entities = 0, prefix_tokens = 0, prefix_declared_names = 0;
    /* the prefix's declarations get symbols, and its droppable functions
       code, only when used (-fno-cxx-prefix-lazy) */
    bool prefix_lazy = false;
    /* OPTIMIZATION: the prefix's thread_local variables, found once: each
       translation unit's lowering looks for them (no later declaration
       makes another of the prefix's entities one) */
    OwnedArray<sema::Declared> prefix_thread_locals;
    void note_inert_candidates();
    void note_prefix_end(size_t token_count, bool lazy)
    {
        prefix_lazy = lazy;
        prefix_entities = entity_table.size();
        prefix_declared_names = declared_names.size();
        prefix_tokens = static_cast<uint32_t>(token_count);
        const Entities &entities = entity_table;
        prefix_thread_locals.resize(0);
        for (uint32_t i = 1; i < prefix_entities; i++) {
            const Entity &x = entities[EntityIndex{i}];
            if (x.kind == Entity::Kind::Variable && x.c11_thread_local)
                prefix_thread_locals.append(declared_of(EntityIndex{i}));
        }
    }
    /* all: the project's templates too, not only the system headers'
       (-fcxx-prefix-early): what a later declaration could change is noted,
       for early_instantiation_changed to ask at the end */
    void instantiate_so_far(bool all = false);
    /* whether the translation unit declared something after the prefix that
       an early instantiation should have seen ([temp.point]/7): the file is
       then to be compiled without it.  Errors the early instantiation makes
       possible are its caller's to retry the same way. */
    bool early_instantiation_changed() const;
    void tree_grew()
    {
        syntax_cx.nodes = tree.node_data();
        syntax_cx.child_lists = tree.child_data();
    }
    /* what allocation_names_spelled answered while the tokens were not
       all made, or none */
    uint32_t allocation_names_answered = UINT32_MAX;
    /* the operator new and delete tokens made so far */
    /* (before: only the names spelled before that token, which are all
       a lookup there can find) */
    uint32_t allocation_names_spelled(TokenIndex before = {});
    /* one declaration of a declaration-seq */
    AnalysisResult declaration(SyntaxRef n);
    /* for -fcxx-dump=type-claims: the value of each analysed prvalue that
       analysis did not fold and the evaluator of constant expressions can
       (expression/constant-evaluation.cpp), into its analysed_expression, so
       that the claims have clang check the evaluator's values too */
    void evaluate_analysed_expressions();

    Types type_table;
    Entities entity_table;
    /* the EnumProperties of the enumerations (sema::Enumeration) */
    StableArray<EnumProperties> enum_records;
    /* the enumerators of every enumeration, each one's in a run of this array
       (EnumProperties::first_enumerator, enumerator_count) */
    OwnedArray<sema::Enumerator> enumerator_lists;
    /* e as a class, none if it is no class */
    Optional<sema::Class> as_class(EntityIndex e) const;
    /* e, which is known to be a class (checked) */
    sema::Class class_of(EntityIndex e) const;
    sema::Class class_of(sema::Class) const = delete;
    sema::Class class_of(sema::Scope) const = delete;
    Optional<sema::Class> as_class(sema::Class) const = delete;
    Optional<sema::Class> as_class(sema::Scope) const = delete;
    Optional<sema::Class> class_or_none(sema::Class) const = delete;
    Optional<sema::Class> class_or_none(sema::Scope) const = delete;
    /* the other handles (sema/function.h, variable.h, ...) */
    /* the index a handle holds, 0 for none: for callers not yet typed */
    template <class Handle>
    static EntityIndex index_of(const Optional<Handle> &h)
    {
        if (!h)
            return {};
        return h.value();
    }
    /* a handle's optional as the optional of any entity */
    template <class Handle>
    static Optional<sema::Declared> as_declared(const Optional<Handle> &h)
    {
        if (!h)
            return {};
        return sema::Declared(h.value());
    }
    Optional<sema::Function> function_or_none(EntityIndex e) const;
    Optional<sema::Pack> pack_or_none(EntityIndex e) const;
    Optional<sema::Variable> variable_or_none(EntityIndex e) const;
    Optional<sema::Field> field_or_none(EntityIndex e) const;
    Optional<sema::TemplateName> template_name_or_none(EntityIndex e) const;
    Optional<sema::Declared> declared_or_none(EntityIndex e) const;
    /* the entity a field holds (a NodeSlot's or a value's bits): none for 0 */
    Optional<sema::Declared> declared_in_field(uint64_t field) const
    {
        return declared_or_none(entity_index_in(field));
    }
    /* ... which is known to hold one */
    sema::Declared declared_of_field(uint64_t field) const
    {
        return declared_of(entity_index_in(field));
    }
    /* the entity made number n, in the order the table holds them */
    Optional<sema::Declared> declared_numbered(size_t n) const
    {
        return declared_or_none(EntityIndex{static_cast<uint32_t>(n)});
    }
    Optional<sema::Function> as_function(EntityIndex e) const;
    /* e, which is known to be an entity (checked), of whatever kind */
    sema::Declared declared_of(EntityIndex e) const;
    Optional<sema::TemplateName> as_template_name(EntityIndex e) const;
    sema::TemplateName template_name_of(EntityIndex e) const;
    Optional<sema::FunctionOrVariable>
    as_function_or_variable(EntityIndex e) const;
    sema::FunctionOrVariable function_or_variable_of(EntityIndex e) const;
    Optional<sema::VariableOrBinding>
    as_variable_or_binding(EntityIndex e) const;
    sema::VariableOrBinding variable_or_binding_of(EntityIndex e) const;
    Optional<sema::FieldOrFunction> as_field_or_function(EntityIndex e) const;
    sema::FieldOrFunction field_or_function_of(EntityIndex e) const;
    sema::Function function_of(EntityIndex e) const;
    /* the entity the last declarator declared, which is a function (checked) */
    sema::Function last_declared_function() const
    {
        return function_of(index_of(last_declared));
    }
    sema::Field last_declared_field() const
    {
        return field_of(index_of(last_declared));
    }
    Optional<sema::Variable> as_variable(EntityIndex e) const;
    sema::Variable variable_of(EntityIndex e) const;
    Optional<sema::Field> as_field(EntityIndex e) const;
    sema::Field field_of(EntityIndex e) const;
    Optional<sema::Typedef> as_typedef(EntityIndex e) const;
    sema::Typedef typedef_of(EntityIndex e) const;
    Optional<sema::Namespace> as_namespace(EntityIndex e) const;
    sema::Namespace namespace_of(EntityIndex e) const;
    sema::FunctionDeclaration new_function(uint32_t name, sema::Scope scope);
    /* the writer of an existing function's declaration */
    sema::FunctionDeclaration declaration_of(sema::Function f);
    sema::DeclaredDeclaration declaration_of(sema::Declared d);
    sema::ScopeDeclaration declaration_of(sema::Scope s);
    sema::DeclaredDeclaration new_held_name(uint32_t name, sema::Scope scope);
    /* an entity of KIND, made in SCOPE, its facts recorded through the handle */
    sema::DeclaredDeclaration new_entity(Entity::Kind kind, uint32_t name,
                                         sema::Scope scope);
    /* the entity with C language linkage of that name and kind, 0 if none */
    Optional<sema::Declared> c_linkage_entity(uint32_t name,
                                              Entity::Kind kind) const
    {
        return declared_or_none(entity_table.find_c_linkage(name, kind));
    }
    /* the entities created from a point on (a class's members declared since
       its body began): a mark, how many came after it, the i'th of them */
    struct EntityMark {
        uint32_t first;
    };
    EntityMark entity_mark() const
    {
        return EntityMark{entity_table.size()};
    }
    uint32_t entities_created_since(EntityMark mark) const
    {
        return entity_table.size() - mark.first;
    }
    sema::Declared entity_created_since(EntityMark mark, uint32_t i) const
    {
        return declared_of(EntityIndex{mark.first + i});
    }
    /* whether any entity was created since the mark, whether d was */
    bool entities_created_after(EntityMark mark) const
    {
        return entity_table.size() != mark.first;
    }
    bool created_since(EntityMark mark, sema::Declared d) const
    {
        return d.index().index() >= mark.first;
    }
    /* the mark just after class c: what was created after it, its members
       included */
    EntityMark entity_mark_after(sema::Class c) const
    {
        return EntityMark{c.index().index() + 1};
    }
    /* the entities of numbers first, first + 1, ... up to the table's end as
       it is when each is reached (entities made in the loop are visited) */
    class DeclaredRange
    {
      public:
        class Iterator
        {
          public:
            sema::Declared operator*() const
            {
                return analysis->declared_numbered(number).value();
            }
            Iterator &operator++()
            {
                number++;
                return *this;
            }
            bool operator!=(const Iterator &) const
            {
                return number < analysis->entity_table.size();
            }

          private:
            friend class DeclaredRange;
            const SemanticAnalysis *analysis;
            uint32_t number;
            Iterator(const SemanticAnalysis *a, uint32_t n)
                : analysis(a), number(n)
            {
            }
        };
        Iterator begin() const
        {
            return {analysis, first};
        }
        Iterator end() const
        {
            return {analysis, first};
        }

      private:
        friend class SemanticAnalysis;
        const SemanticAnalysis *analysis;
        uint32_t first;
        DeclaredRange(const SemanticAnalysis *a, uint32_t f)
            : analysis(a), first(f)
        {
        }
    };
    DeclaredRange declared_from(uint32_t first_number) const
    {
        return {this, first_number};
    }
    DeclaredRange declared_after(sema::Declared d) const
    {
        const EntityIndex e = d;
        return {this, e.index() + 1};
    }
    sema::VariableDeclaration new_variable(uint32_t name, sema::Scope scope);
    sema::TypedefDeclaration new_typedef(uint32_t name, sema::Scope scope);
    sema::NamespaceDeclaration new_namespace(uint32_t name, sema::Scope scope);
    sema::ScopeDeclaration new_block_scope(sema::Scope outer);

  private:
    struct FunctionTemplate;
    struct InstantiationRecord;

  public:
    friend struct sema::ConstructorSteps;
    friend class sema::Template;
    friend class sema::Specialization;
    Optional<sema::Template> as_template(EntityIndex e) const;
    Optional<sema::Specialization> as_specialization(EntityIndex e) const;
    sema::ClassDeclaration new_class(uint32_t name, sema::Scope scope);
    sema::StructuredBindingDeclaration
    new_structured_binding(uint32_t name, sema::Scope scope);
    sema::PackDeclaration new_pack(uint32_t name, sema::Scope scope);
    sema::EnumerationDeclaration new_enumeration(uint32_t name,
                                                 sema::Scope scope);
    /* an enumeration whose declaration is recorded again: a redeclaration,
       its head, a definition analysis gave up in */
    sema::EnumerationDeclaration declaring(sema::Enumeration enumeration);
    /* a new enumerator, and one whose record is written again */
    sema::EnumeratorDeclaration new_enumerator(uint32_t name,
                                               sema::Scope scope);
    sema::EnumeratorDeclaration declaring(sema::Enumerator enumerator);
    sema::DependentValueDeclaration new_dependent_value(uint32_t name,
                                                        sema::Scope scope);
    sema::DependentWrittenDeclaration new_dependent_written(uint32_t name,
                                                            sema::Scope scope);
    Optional<sema::Enumerator> as_enumerator(EntityIndex e) const;
    sema::Enumerator enumerator_of(EntityIndex e) const;
    Optional<sema::StructuredBinding>
    as_structured_binding(EntityIndex e) const;
    sema::StructuredBinding structured_binding_of(EntityIndex e) const;
    Optional<sema::Pack> as_pack(EntityIndex e) const;
    sema::Pack pack_of(EntityIndex e) const;
    Optional<sema::DependentMember> as_dependent_member(EntityIndex e) const;
    sema::DependentMember dependent_member_of(EntityIndex e) const;
    Optional<sema::TypeTransformation>
    as_type_transformation(EntityIndex e) const;
    sema::TypeTransformation type_transformation_of(EntityIndex e) const;
    Optional<sema::DependentValue> as_dependent_value(EntityIndex e) const;
    sema::DependentValue dependent_value_of(EntityIndex e) const;
    Optional<sema::DependentWritten> as_dependent_written(EntityIndex e) const;
    sema::DependentWritten dependent_written_of(EntityIndex e) const;
    Optional<sema::Scope> as_scope(EntityIndex e) const;
    Optional<sema::FunctionType> as_function_type(QualifiedType t) const;
    Optional<sema::PointerType> as_pointer_type(QualifiedType t) const;
    Optional<sema::ReferenceType> as_reference_type(QualifiedType t) const;
    Optional<sema::ArrayType> as_array_type(QualifiedType t) const;
    Optional<sema::MemberPointerType>
    as_member_pointer_type(QualifiedType t) const;
    sema::Namespace declare_namespace(uint32_t name, sema::Scope scope,
                                      bool is_inline);
    void nominate(sema::Scope scope, sema::Namespace nominated, TokenIndex at);
    /* a scope held as an index, unchecked: a class given up after an error
       is still the scope its members were declared in */
    sema::Scope scope_at(EntityIndex e) const
    {
        return {sema::indexed, e};
    }
    /* the scope a class or namespace entity is */
    sema::Scope scope_at(sema::Declared d) const;
    /* the scope e is, none for no entity */
    Optional<sema::Scope> optional_scope(EntityIndex e) const
    {
        if (!e)
            return {};
        return scope_at(e);
    }
    /* [namespace.std]: namespace std, where it has been declared */
    Optional<sema::Scope> std_scope() const;
    sema::Scope global_scope() const
    {
        return scope_at(EntityIndex{});
    }
    /* the scope e is declared in */
    sema::Scope declaring_scope(EntityIndex e) const
    {
        return entity_table[e].enclosing;
    }
    /* the function type of e, a function */
    /* [basic.stc.dynamic.deallocation]/2: f is a destroying operator delete
       (its second parameter std::destroying_delete_t) */
    bool is_destroying_delete(sema::Function f) const
    {
        const sema::FunctionType ft = signature(f);
        return ft.parameter_count() == 2 &&
               destroying_delete_tag(ft.parameters()[1]);
    }
    sema::FunctionType signature(EntityIndex e) const
    {
        return {*this, entity_table[e].type.unqualified()};
    }
    bool array_from_array(sema::Class c,
                          const OwnedArray<ExpressionMeaning> &arguments) const;
    bool holds_subobject(sema::Class c, sema::Class k) const;
    bool deduces_noexcept(QualifiedType p, size_t explicit_count) const;
    sema::Template new_template(const FunctionTemplate &record);
    sema::Specialization new_specialization(const InstantiationRecord &record);
    /* none for EntityIndex{} */
    /* gives c up after an error: it is no longer declared() */
    void abandon(sema::Class c);
    Optional<sema::Class> class_or_none(EntityIndex e) const;
    /* the scope c is, for a lookup; EntityIndex{}, no scope, for none */
    sema::Scope scope_of(Optional<sema::Class> c) const;
    /* the class t is the type of, complete or not */
    Optional<sema::Class> as_class(QualifiedType t) const;
    /* the class t is the type of, known to be one (also one given up
       after an error) */
    sema::Class class_of(QualifiedType t) const;
    /* class_or_none of the entity of type t: none when it has none */
    Optional<sema::Class> class_or_none(QualifiedType t) const;
    /* e as an enumeration, none if it is no enumeration */
    Optional<sema::Enumeration> as_enumeration(EntityIndex e) const;
    Optional<sema::Enumeration> as_enumeration(sema::Declared d) const;
    Optional<sema::Enumeration>
    as_enumeration(Optional<sema::Declared> d) const;
    /* the enumeration t is the type of, complete or not */
    Optional<sema::Enumeration> as_enumeration(QualifiedType t) const;
    /* the enumeration t, none if t is no complete enumeration */
    Optional<sema::Enumeration> enumeration_of(QualifiedType t) const;
    /* whether t is a scoped, or an unscoped, enumeration type
       ([dcl.enum]/2), complete or not */
    bool scoped_enumeration(QualifiedType t) const;
    bool unscoped_enumeration(QualifiedType t) const;
    /* [abi:mangling-scope]: per local class, enumeration or static local
       variable, its number among the function's earlier ones of its name,
       plus one (0: not counted yet).  The count scans the entities made
       between the function and it, which never change once it is made:
       counted once, not for every symbol whose name holds it */
    mutable OwnedArray<uint32_t> local_entity_ordinals;
    /* the closure types made, in increasing order: numbering one among
       its context's looks at these, not at every entity */
    OwnedArray<sema::Class> closure_entities;
    /* [expr.const]/4: the values of the variables marked wide_value */
    struct WideVariable {
        Optional<sema::Declared> entity;
        common::UInt128 value = 0;
    };
    OwnedArray<WideVariable> wide_variables;
    /* [dcl.asm] each asm-declaration's string-literal token, in order */
    OwnedArray<TokenIndex> file_asms;
    common::UInt128 wide_variable_value(sema::Variable e) const;
    /* the fraction bits of the target's long double: 52 binary64, 63 x87's
       80 bits, 112 binary128 */
    uint8_t long_double_fraction_bits() const
    {
        return tokens.files.behavior.long_double_fraction_bits;
    }
    OwnedArray<AnalysedDeclaration> declarations;
    /* [impl.clang] the declarations whose only error is that a
       specialization they use failed to instantiate: clang reports the
       error inside the instantiation, and judges the use well-formed */
    OwnedArray<SyntaxRef> failed_instantiation_uses;
    /* [temp.dep.candidate]/1: a call in an instantiated body whose name
       neither unqualified lookup at the definition nor argument-dependent
       lookup found so far; argument-dependent lookup is at the point of
       instantiation, which for these is the end of the translation unit
       (end_translation_unit checks the associated namespaces again) */
    struct LateUndeclaredCall {
        TokenIndex at;
        uint32_t name = 0;
        uint32_t first_space = 0, space_count = 0;
    };
    OwnedArray<LateUndeclaredCall> late_undeclared_calls;
    OwnedArray<sema::Scope> late_undeclared_spaces;
    void check_late_undeclared_calls();
    void note_late_undeclared_call(TokenIndex at, uint32_t name,
                                   const OwnedArray<sema::Scope> &spaces);
    OwnedArray<UnsupportedConstruct> unsupported;
    /* the names held (note_held) by the declarations being analysed */
    OwnedArray<sema::Declared> held_pending;
    /* where the refusals of the declaration being analysed start in
       `unsupported`: a name held while analysing it is held for the first */
    size_t declaration_refusals = 0;
    /* scopes the declaration being analysed left with names not all known
       (unknown_names): it gives them their reason when it is refused */
    OwnedArray<sema::Scope> unknown_scopes_pending;
    OwnedArray<UnsupportedConstruct> body_failures;
    /* some variable is c11_thread_local: lowering looks for those only then */
    bool thread_locals_declared = false;
    /* the strings entity::target_features names, each NUL-terminated */
    OwnedBuffer target_strings;
    /* whether the token is in a system header (clang's; lowering) */
    bool token_in_system_header(TokenIndex at) const
    {
        return in_system_header(at);
    }
    OwnedArray<DeclaredName> declared_names;
    OwnedArray<AnalysedExpression> expressions;
    /* per semantic node, the index in expressions of the last expression
       appended with it as its meaning's node (UINT32_MAX: none); a stale
       one (expressions resized back) is told by its node */
    OwnedArray<uint32_t, SemanticIndex> latest_expression_of_node;
    void note_expression_of(SemanticIndex node)
    {
        if (node.index() >= latest_expression_of_node.size()) {
            size_t was = latest_expression_of_node.size();
            size_t grown = was * 2;
            if (grown < size_t{node.index()} + 1)
                grown = size_t{node.index()} + 1024;
            latest_expression_of_node.resize(grown);
            for (size_t i = was; i < grown; i++)
                latest_expression_of_node[SemanticIndex(
                    static_cast<uint32_t>(i))] = UINT32_MAX;
        }
        latest_expression_of_node[node] = expressions.size();
    }
    /* the index of the last expression whose meaning's node is node, or
       expressions.size() if there is none */
    size_t latest_expression(SemanticIndex node) const
    {
        if (node.index() < latest_expression_of_node.size()) {
            uint32_t k = latest_expression_of_node[node];
            if (k == UINT32_MAX)
                return expressions.size();
            if (k < expressions.size() && expressions[k].meaning.node == node)
                return k;
        }
        for (size_t i = expressions.size(); i-- > 0;)
            if (expressions[i].meaning.node == node)
                return i;
        return expressions.size();
    }
    /* the semantic tree of every definition analysed */
    SemanticTree semantics;
    /* the entities a declaration of declarations defined with a tree
       (entity::definition): functions, and variables of namespace scope
       with an initializer */
    struct DefinitionRecord {
        SyntaxRef declaration = 0;
        EntityIndex entity = 0;
    };
    OwnedArray<DefinitionRecord> definitions;
    /* the static data members a constexpr declaration at namespace scope
       defines or redeclares ([depr.static.constexpr]/1): emitted weak,
       whether used or not */
    OwnedArray<sema::Variable> weak_static_members;
    /* the non-static data members of the classes (entity::first_member) */
    OwnedArray<sema::Field> class_members;
    /* the direct base class subobjects of the classes (entity::first_base) */
    OwnedArray<sema::Base> class_bases;
    /* the virtual base subobjects of the classes
       (entity::first_virtual_base) */
    OwnedArray<sema::Base> class_virtual_bases;
    /* the classes of the vbase offsets of the virtual tables
       (dynamic_class::first_vbase_entry) */
    OwnedArray<sema::Class> vbase_entries;
    /* the virtual base subobject of class c whose class is v, 0 if v is
       no virtual base of c */
    Optional<sema::Field> virtual_base_of(sema::Class c, sema::Class v) const;
    /* [abi:class-types] III: whether the virtual base class v is the
       primary base of class k, of its primary base, and so on (an
       indirect primary base): it is allocated with that base, not as a
       virtual base of the class k is a base of */
    bool primary_chain_has(sema::Class k, sema::Class v) const;
    /* the virtual bases of class c in inheritance graph order (preorder,
       [abi:class-types] III) */
    void virtual_bases_in_graph_order(sema::Class c,
                                      OwnedArray<sema::Class> &out) const;
    /* the base class subobjects of class base in an object of class c:
       through non-virtual bases only, and in all ([class.mi]/4: a virtual
       base is one subobject however many paths lead to it) */
    uint32_t nonvirtual_subobjects(sema::Class c, sema::Class base) const;
    uint32_t base_subobjects(sema::Class c, sema::Class base) const;
    /* ... of two entities a name or a type gave, 0 unless both are classes */
    uint32_t base_subobjects(sema::Class c,
                             Optional<sema::Declared> base_declared) const;
    /* the direct non-virtual base of c on a non-virtual path to base */
    Optional<sema::Field> nonvirtual_step(sema::Class c,
                                          sema::Class base) const;
    /* the dynamic classes (entity::dynamic) and their virtual tables'
       functions (dynamic_class::first_slot) */
    OwnedArray<DynamicClass> dynamic_classes;
    /* by entity, 1 for a dynamic class: a walk over every entity asks this
       first, without reading the entity's records */
    OwnedArray<uint8_t, EntityIndex> dynamic_marks;
    OwnedArray<sema::Function> vtable_slots;
    OwnedArray<int64_t> vtable_adjustments;
    /* per slot, for a function returning a pointer or reference to a
       class: the class its callers through this slot expect (0: another
       return type), and what a return-adjusting thunk adds to the
       overrider's result to make that ([class.virtual]/8, set by
       dynamic_class_offsets) */
    OwnedArray<Optional<sema::Class>> vtable_returns;
    OwnedArray<int64_t> vtable_return_adjustments;
    Optional<sema::Class> returned_class(sema::Function f) const;
    uint64_t base_path_offset(sema::Class c, sema::Class base) const;
    OwnedArray<VtableGroup> vtable_groups;
    /* while a class's group is made: per slot, whether the class itself
       overrides it (its thunk's adjustment is the group's offset, known
       after the layout: dynamic_class_offsets) */
    OwnedArray<bool> vtable_own;
    struct GroupSource {
        EntityIndex base = 0;
        Optional<sema::Class> virtual_class;
        uint64_t offset = 0;
    };
    OwnedArray<GroupSource> vtable_group_sources;
    void dynamic_class_offsets(sema::Class c);
    Optional<const DynamicClass &> dynamic_of(sema::Class c) const
    {
        uint32_t dynamic = entity_table[c].details().dynamic;
        if (!dynamic)
            return none_value;
        return dynamic_classes[dynamic - 1];
    }
    /* t, or the type a reference t refers to ([dcl.ref]) */
    QualifiedType referenced_type(QualifiedType t) const
    {
        const struct Type &r = type_table[t.unqualified()];
        if (r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference)
            return r.operand;
        return t;
    }
    /* t, or the innermost element type of an array t ([dcl.array]) */
    QualifiedType element_type(QualifiedType t) const
    {
        while (type_table[t.unqualified()].kind == Type::Kind::Array)
            t = type_table[t.unqualified()].operand;
        return t;
    }
    /* the class of type t or of its innermost array element, 0 for any
       other type */
    Optional<sema::Class> element_class(QualifiedType t) const;
    /* whether entity k is a class (not a union or an enumeration) */
    SemanticIndex std_identity_argument(SemanticIndex node) const;
    bool constant_p_call(SemanticIndex node) const;
    /* class c declares a constructor template not deleted on its first
       declaration (a user-declared constructor, [impl.clang]) */
    bool has_user_constructor_template(sema::Class c) const;
    /* whether entity e has a name and it is spelled text */
    bool named(sema::Declared e, const char *text) const;
    /* class x's non-static data members, in declaration order
       (entity::first_member) */
    /* class x's direct base class subobjects, in order
       (entity_details::first_base) */
    sema::Class base_class_of(EntityIndex base_spec) const;
    /* class x's constructors that are called, in the order of the chain:
       not the trivial and deleted implicit ones (every_constructor) */
    ConstructorChain constructors_of(const Entity &x) const;
    ConstructorChain constructors_of(sema::Class c) const;
    /* the constructors nothing calls (trivial or deleted implicit ones) */
    ConstructorChain uncalled_constructors_of(sema::Class c) const;
    /* the function first and the later ones of its name in its scope */
    /* the entity bound to name in scope (entity_table.find), or none */
    Optional<sema::Declared> find_declared(EntityIndex scope,
                                           uint32_t name) const
    {
        return declared_or_none(entity_table.find(scope, name));
    }
    OverloadChain overloads_of(sema::Declared first) const
    {
        return overloads_of(first.index());
    }
    OverloadChain overloads_of(Optional<sema::Declared> first) const
    {
        return overloads_of(index_of(first));
    }
    OverloadChain overloads_of(EntityIndex first) const
    {
        return {entity_table, first, EntityIndex{}};
    }
    bool is_class_entity(EntityIndex k) const
    {
        return k && entity_table[k].kind == Entity::Kind::ClassType;
    }
    /* whether t, cv-qualified or not, is a class type or a union */
    bool is_class_type(QualifiedType t) const
    {
        return type_table[t.unqualified()].kind == Type::Kind::ClassType;
    }
    bool abstract_class(QualifiedType t) const;
    /* whether the function declarator whose parameters-and-qualifiers is
       parameters is a function-definition's: its tokens after the
       parameters reach { or : or try before ; , = or an unbalanced ) */
    bool defines_function(SyntaxRef parameters) const;
    /* the keyword node n begins with, none when it begins with a node or
       a token that is not a keyword */
    StandardKeyword leading_keyword(SyntaxRef n) const
    {
        if (!tree[n].child_count || !tree.children(n)[0].is_token())
            return StandardKeyword::None;
        return syntax_parser.keyword_of(
            tokens[TokenIndex{tree.children(n)[0].index()}]);
    }
    /* whether x is the keyword k */
    bool is_keyword(SyntaxElement x, StandardKeyword k) const
    {
        return x.is_token() && syntax_parser.keyword_of(tokens[x.token()]) == k;
    }
    /* [abi:calls]: whether class c is passed and returned as C's struct,
       not "non-trivial for the purposes of calls" (ext/clang/class-traits.cpp,
       with [impl.clang] trivial_abi) */
    bool passes_in_registers(sema::Class c) const;
    /* ... and has a destructor, which the called function then runs on its
       parameter */
    bool destroyed_by_callee(QualifiedType t) const;
    /* whether an object of type t has a pointer to data member in it,
       whose null value is not all zero bits */
    bool holds_data_member_pointer(QualifiedType t) const;
    /* [impl.clang] -Wglobal-constructors and -Wexit-time-destructors, asked
       by the lowering of variable e of static storage duration, which
       knows whether its initialization is code and whether it is destroyed
       (ext/clang/static-storage-warnings.cpp) */
    void warn_static_storage(sema::Declared e, bool dynamic_initialization,
                             bool destroyed) const;
    uint64_t member_pointer_offset(sema::Field member) const;
    /* [class.copy.elision]/1.1 as clang applies it (its NRVO): the automatic
       variable a return statement's operand copies, 0 if none; the one
       every return statement of a function body returns, 0 if none */
    Optional<sema::Variable>
    returned_variable(SemanticIndex return_operand) const;
    Optional<sema::Variable> named_return_variable(SemanticIndex body) const;
    void find_named_return(SemanticIndex statement,
                           Optional<sema::Variable> &found, bool &mixed) const;
    bool trivial_for_calls(sema::Class c) const;
    bool passable_through_ellipsis(sema::Class c) const;
    bool copy_or_move_available(sema::Class c) const;
    bool trivial_abi_applies(sema::Class c) const;
    bool passes_by_dropped_trivial_abi(sema::Class c) const;
    /* sema::Class::empty of a class; an undefined base, whose error is
       reported, has nothing in it */
    bool empty_class(sema::Class c) const;
    /* a class whose implicit copy reads no value: no union, no scalar
       or array subobject ([class.copy.ctor]/14) */
    /* (empty_unions: a union of no member reads nothing either, as for
       a mutable member, [impl.clang]) */
    bool copy_reads_nothing(sema::Class c, bool empty_unions = false) const;
    /* the explicit instantiation a function is the subject of, its own or
       its class's ([temp.explicit]/10) */
    EntityDetails::InstantiationKind
    explicitly_instantiated(sema::Declared f) const;
    /* [ext.clang] the functions defined in more than one target_version
       version (another_function_version) */
    OwnedArray<sema::Function> multiversioned_functions;
    /* the explicit instantiation of the class a member function is of */
    EntityDetails::InstantiationKind
    class_explicitly_instantiated(const Entity &x) const;
    /* [temp.expl.spec]: the class is an explicit specialization */
    bool is_explicit_specialization(sema::Class c) const
    {
        return explicitly_specialized_class(declared_or_none(c));
    }
    /* ... the variable, one of a variable template */
    bool is_explicit_specialization(sema::Variable v) const
    {
        const InstantiationRef record = entity_table[v].instantiation;
        return record && instantiations[record].explicit_specialization;
    }
    /* [temp.explicit]/1: e explicitly instantiated, a declaration (extern)
       or a definition */
    void mark_explicit_instantiation(sema::Declared e, bool extern_);
    /* the function of the overload set that starts at first with type and
       member_cv cv and member_ref ref, 0 if none ([dcl.meaning]/1: the one
       a member declarator declares again) */
    Optional<sema::Function>
    overload_of_type(Optional<sema::Declared> first_declared,
                     QualifiedType type, Qualifiers cv, RefQualifier ref,
                     bool ignore_exception_specification = false) const;
    /* [basic.types]/10: whether t is a literal type (unknown:
       analysis cannot tell; basic/literal-types.cpp) */
    Constness literal_type(QualifiedType t) const;
    Constness implicit_default_constexpr(sema::Class c) const;
    Constness subobject_default_constexpr(sema::Class k) const;
    Constness literal_class(sema::Class c) const;
    /* [special]: which special member functions are trivial
       (class/triviality.cpp) */
    bool bases_construct_nothing(sema::Class c) const;
    /* C++03 ([class.ctor]/5 there): the implicit default constructor
       would be trivial, whatever makes its definition ill-formed */
    bool trivial_default_constructor(sema::Class c) const;
    bool copies_bytes(sema::Class c) const;
    /* [expr.const]: the value of the integer, enumeration or bool expression
       n when its evaluation is a constant expression; false: it is not
       one.  manifest: n is of an initializer that is constant data
       ([expr.const]/14), where __builtin_is_constant_evaluated is true.  Evaluates, so no other
       thread may use the analysis meanwhile (lowering to VIR asks one at a
       time) */
    bool integer_constant(SemanticIndex n, uint64_t &value,
                          bool manifest = false);
    /* whether a value found since `asked` was cleared depends on that mode */
    bool &asked_constant_evaluated()
    {
        return evaluation_trace.asked_constant_evaluated;
    }
    /* whether `init` is a constant initializer of a variable of type t, and
       its value as the tree of constants, address trees (an object's
       address, a reference's binding) and lists that lowering emits as data
       (0: there is none) */
    Constness constant_tree(QualifiedType t, SemanticIndex init,
                            sema::Variable variable, SemanticIndex &result);
    /* ... of constant data, a 128-bit integer expression: its 16 bytes, little-endian,
       written at `bytes` */
    bool wide_integer_constant(SemanticIndex n, uint8_t *bytes, bool manifest);
    /* [ext:clang_vla] node's value as clang folds an array bound or static
       initializer that is no constant expression and reads nothing
       ((long)(char *)0 + 1) */
    Constness fold_constant(SemanticIndex node, ConstantValue &v,
                            bool manifest = true);
    /* ... of constant data, a float or double expression: the value as a double's
       bits, as a Constant node holds it */
    bool floating_constant(SemanticIndex n, uint64_t &bits, bool manifest);
    /* [dcl.fct.def.delete]: which defaulted special member functions are
       defined as deleted (class/deleted-special-members.cpp) */
    bool default_constructor_deleted(sema::Class c) const;
    bool may_be_default_constructible(sema::Class c);
    bool destructor_deleted(sema::Class c) const;
    /* (the classes already found not deleted in this query: a class's
       virtual bases are its bases' too, which would be walked again) */
    bool destructor_deleted_in(sema::Class c,
                               OwnedArray<sema::Class> &seen) const;
    /* ~X() as declared, or an implicit one that is called (0: neither) */
    Optional<sema::Function> destructor_of(sema::Class c) const;
    bool redeclares_destructor(sema::Class c, bool constrained) const;
    AnalysisResult select_destructor(sema::Class c, SyntaxRef n,
                                     sema::Function prior, sema::Function made);
    bool destructor_inaccessible(sema::Class c) const;
    bool temporary_destructor_unusable(sema::Class c) const;
    AnalysisResult temporary_destroyed(TokenIndex at,
                                       const ExpressionMeaning &m);
    bool trivial_special_members(sema::Class c) const;
    Optional<sema::Class> class_or_reference_to(QualifiedType t) const;
    bool copy_or_move_constructor(sema::Class c, sema::Function k) const;
    /* [class.copy.elision]/3: c has constructor templates and a deleted
       copy constructor */
    bool template_beside_deleted_copy(sema::Class c) const;
    bool declares_move_constructor(sema::Class c) const;
    void declared_special_members(sema::Class c, ImplicitMember kind,
                                  OwnedArray<sema::Function> &out) const;
    void special_members(sema::Class c, ImplicitMember kind,
                         OwnedArray<sema::Function> &out) const;
    void sequence_right_first(ExpressionMeaning &m);
    bool trivial_member(sema::Class c, ImplicitMember kind) const;
    bool explicit_default_constructor(sema::Class c) const;
    /* whether the destructor of subobject class k is not accessible from
       the destructor or constructor of class c ([class.access.base]/1) */
    bool subobject_destructor_inaccessible(sema::Class c, sema::Class k) const;
    Optional<sema::Variable> implicitly_movable(SyntaxElement operand);
    /* [class.copy.elision]/3, a returned entity of another class */
    bool same_specifiers_but_extern(SyntaxRef a, SyntaxRef b);
    bool names_class_call(SyntaxElement e, sema::Class c);
    bool names_member_returning_reference(SyntaxElement e, sema::Class c);
    bool same_ptr_operators(SyntaxElement a, SyntaxElement b);
    bool base_class_of(QualifiedType base, QualifiedType derived);
    bool takes_only_lvalue_of(QualifiedType result, QualifiedType from);
    AnalysisResult move_to_other_class(SyntaxRef n, ExpressionMeaning &m,
                                       QualifiedType returns);
    /* whether destroying an object of class c runs code */
    bool destroys(sema::Class c) const;
    bool user_provided_copy_assignment(sema::Class c) const;
    /* the type's size and alignment in bytes ([expr.sizeof],
       [expr.alignof]), 0 if not complete */
    uint64_t size_of_type(QualifiedType t) const;
    /* __builtin_classify_type (e): the class number of e's type */
    Constness evaluate_classify_type_builtin(const SemanticNode &call,
                                             ConstantValue &v) const;
    /* the implementation-defined choices ([intro.defs]) */
    const ImplementationDefinedBehavior &behavior() const;
    /* [ext:clang_vla] whether t is an array with a run-time bound (its
       size_of_type is 0) */
    bool variable_length_array(QualifiedType t) const;
    /* ... or has one in it: pointed to, referred to, an element or a
       parameter */
    bool has_variable_bound(QualifiedType t) const;
    /* whether a packed class packs a field of a non-POD class (Darwin) */
    bool packs_non_pod_fields() const
    {
        return tokens.files.behavior.packs_non_pod_fields;
    }
    /* the size (and alignment) of a pointer, which a reference member
       takes in a class ([abi:class-types]) */
    uint64_t pointer_size() const;
    /* [expr.sizeof]/5, [expr.add]/5: target size_t and ptrdiff_t. */
    FundamentalType size_fundamental_type() const;
    FundamentalType ptrdiff_fundamental_type() const;
    /* whether the target CPU is x86-64 */
    bool x86_64_target() const;
    uint64_t alignment_of_type(QualifiedType t) const;
    /* the lowest alignment a typedef-name gives type t; the largest number: none does */
    uint32_t lowest_typedef_alignment(QualifiedType t) const;
    /* [class.virtual]/2: whether member function e has the name,
       parameter-type-list and cv-qualification of virtual function g (a
       destructor: whether both are destructors) */
    bool overrides_function(sema::Function e, sema::Function g) const;

    /* the uses of names lookup resolved, each with the entity found:
       what -fcxx-dump=lookup-claims writes for clang to
       check */
    struct NameUse {
        TokenIndex at = 0;
        Optional<sema::Declared> entity;
        SyntaxRef declaration = 0;
    };
    OwnedArray<NameUse> name_uses;
    /* [temp.expl.spec] the name in an explicit specialization's
       definition, which is where the entity it replaces is then declared */
    struct SpecializationName {
        Optional<sema::Declared> entity;
        TokenIndex id;
    };
    OwnedArray<SpecializationName> specialization_names;
    /* whether to record expressions, for the analysis dumps */
    bool record_claims = false;

    /* the syntax tree analysed */
    const Parser &parsed() const
    {
        return syntax_parser;
    }
    /* a token's spelling, as written (an entity's abi_tag, its section) */
    /* a class specialization: its template definition's abi_tag */
    TokenIndex template_abi_tag(sema::Declared e) const;
    size_t token_spelling(TokenIndex i, common::Buffer *out) const
    {
        return tokens.spelling(i, out);
    }
    /* the characters of the ordinary string-literal at t, escapes decoded */
    void string_literal_value(TokenIndex t, OwnedBuffer &out) const
    {
        gnu_asm_string_value(tokens, t, out);
    }
    /* the code units of every string literal, and the value of the one at t
       (its offset and length in them) */
    const uint32_t *string_code_units() const
    {
        return tokens.files.phase7().string_code_units();
    }
    const LiteralValue &literal_value(TokenIndex t) const
    {
        return tokens.files.value_of(tokens[t]);
    }
    bool floating_literal_at(TokenIndex t) const
    {
        return tokens[t].literal == LiteralKind::FloatingPointLiteral;
    }

    /* the closure numbers of the translation unit [impl.clang] gives a
       lambda whose closure has no mangling number ($_N, in the order the
       symbols of their members are made); numbered only when allowed (by
       lowering) */
    mutable OwnedArray<sema::Declared> unnumbered_closures;
    mutable bool number_closures = false;

    /* [stmt.dcl]/2, [class.temporary]/4: the destructor of the object of
       type type, or of its elements when an array (0: none); element is
       the innermost element type (type itself when not an array) */
    Optional<sema::Function> element_destructor(QualifiedType type,
                                                QualifiedType &element) const;
    /* element_destructor as the object code has it: none for one clang
       emits no call of (elided_destructor) */
    Optional<sema::Function> emitted_destructor(QualifiedType type,
                                                QualifiedType &element) const;
    bool elided_destructor(sema::Function d) const;
    /* the i-th type of a dynamic exception specification that allows types */
    /* the node of a placement allocation call's argument node whose value or address is kept: a
       reference parameter's object (the deallocation function binds its own reference) */
    SemanticIndex placement_argument_saved(SemanticIndex node) const;
    TypeIndex exception_type(const ExceptionSpecification &allowed,
                             uint32_t i) const;
    /* [dcl.init.aggr]/4: whether the member has an element in the
       initializer list of its class (not an unnamed bit-field) */
    bool initializer_member(sema::Field member) const;
    /* [class.mem]/10: whether a member or base of the class has a default
       member initializer (value-initialization is more than zeros) */
    bool has_default_member_initializer(sema::Class c) const;
    bool default_initializers_name_nothing(sema::Class c) const;
    bool has_mutable_subobject(QualifiedType type) const;
    /* [cmp.categories]: the values of a comparison category's less,
       equivalent, greater and unordered (a strong ordering's unordered:
       0), as the program's <compare> declares them (the class has one
       integral member); computed once per category, at its first built-in
       <=> (ordering_values) */
    struct OrderingCategory {
        Optional<sema::Declared> category;
        /* whether the four values are known: none when <compare> declares
           them in a way not followed */
        bool known = false;
        int8_t values[4] = {};
    };
    /* the category's record, none before a built-in <=> of it is analysed */
    Optional<const OrderingCategory &>
    ordering_category_values(sema::Class category) const;

  private:
    /* the node needs rules that are not written: those of the subclause
       that defines its nonterminal, or of the one named */
    /* the construct at n has no rules yet: recorded with the subclause
       and the call site (the check that refused it, for the diagnostic's
       note) */
    AnalysisResult not_supported(SyntaxRef n, CallSite where = CallSite());
    /* ... naming the builtin function called and what about the call has
       no rules yet ("__builtin_x: a pointer to a class"): the error says
       so */
    AnalysisResult not_supported_builtin(SyntaxRef n, const char *subclause,
                                         sema::Function called,
                                         const char *what,
                                         CallSite where = CallSite());
    OwnedObjects<OwnedString> detail_texts;
    void name_unsupported_detail(TokenIndex t, const char *what);
    /* not_supported with what is refused as its detail; the site is the
       caller's (where) */
    AnalysisResult not_supported_because(SyntaxRef n, const char *subclause,
                                         const char *what,
                                         CallSite where = CallSite());
    /* not_supported_because for a refusal that stands for an earlier one:
       the detail names the cause too, "what: caused by [..] file:line
       detail", so the wrapper does not hide it */
    AnalysisResult not_supported_caused_by(SyntaxRef n, const char *subclause,
                                           const char *what,
                                           const UnsupportedConstruct &cause,
                                           CallSite where = CallSite());
    /* ... the cause being the first refusal recorded since there were
       refusals_before of them, if any was */
    AnalysisResult not_supported_since(SyntaxRef n, const char *subclause,
                                       const char *what, size_t refusals_before,
                                       CallSite where = CallSite());
    /* the last refusal recorded gets this text as its detail (a copy) */
    VNOINLINE VCOLD void last_unsupported_detail(const char *text, size_t size);
    /* the last refusal recorded was of a use of e, a name held by a
       declaration not analysed: it names that declaration */
    void last_unsupported_held_by(Optional<sema::Declared> e_declared);
    /* the last refusal is of a name no declaration analysed declares: held
       by the first declaration not parsed that may declare it */
    void last_unsupported_held_by_unparsed(uint32_t name);
    /* the last refusal of an instantiation: the failure of the
       specialization's own analysis, "instantiation refused: [SUBCLAUSE]
       FILE:LINE DETAIL" */
    VNOINLINE VCOLD void
    instantiation_detail(const UnsupportedConstruct &inner);
    /* the last refusal of a constant evaluation: where the evaluator gave
       up, "evaluator met LINE (KIND)" */
    /* the evaluator's last "no rules" line as the last refusal's detail */
    VNOINLINE VCOLD void evaluator_stop_detail();
    /* why constant_expression answered no (1: analysis folded it as not
       constant, 2: no node, 3: the evaluator applied a rule of [expr.const]/5), for evaluator_stop_detail */
    uint8_t constant_stop = 0;
    /* where the evaluator last gave up or refused, for the detail of the
       refusal that follows */
    struct EvaluationTrace {
        /* the line of the last answer "no rules" (nearest the node the
           evaluation started from), 0 if none */
        uint32_t unknown_line{};
        /* with it: the declaration whose unknown value stopped the
           evaluation (entity::holder) */
        NodeIndex unknown_holder;
        /* the line of the last "not a constant expression" answer, and
           whether a rule of [expr.const]/5 gave it */
        uint32_t not_constant_line{};
        bool not_constant_certain{};
        /* the message of the rule the last certain answer applied */
        const char *rule_note = "";
        /* __builtin_is_constant_evaluated or `if consteval` was asked since
           the reader last cleared it: the value depends on the mode */
        bool asked_constant_evaluated{};
        /* a new evaluation: nothing refuted yet */
        void forget_refusal()
        {
            not_constant_line = 0;
            not_constant_certain = false;
            rule_note = "";
        }
    };
    mutable EvaluationTrace evaluation_trace;
    /* whether the last certain "not a constant expression" was a read of a
       variable that is not usable in constant expressions ([expr.const]/5.9) */
    bool not_constant_by_variable_read() const;
    VNOINLINE VCOLD void evaluation_detail(SemanticIndex node, bool gave_up,
                                           const ConstantValue &v);
    AnalysisResult not_supported(SyntaxRef n, const char *subclause,
                                 CallSite where = CallSite());
    /* whether the parser gave up on a part of the declaration */
    bool parsed_completely(SyntaxRef n) const;
    /* n has a syntax error reported and no part kept unparsed */
    bool only_erroneous(SyntaxRef n) const;

    /* the node at, or its first token, violates a rule: the diagnostic,
       naming the subclause */
    AnalysisResult ill_formed(SyntaxRef at, const char *rule,
                              const char *subclause);
    AnalysisResult ill_formed_at_token(TokenIndex at, const char *rule,
                                       const char *subclause);

    /* a rule clang enforces only when asked: ill-formed when the
       diagnostic is an error on this command line, else well-formed with
       the warning (or nothing) */
    /* whether token at comes from a system header (# 1 "f" 3, -isystem) */
    bool in_system_header(TokenIndex at) const;
    /* whether the token is in the main source file (not a header) */
    bool in_main_file(TokenIndex at) const;
    bool postpone_inline_definition(SyntaxRef n, sema::Function f);
    /* the next function_definition is a declaration of the translation
       unit's own (declaration_by_kind) */
    bool function_definition_postponable = false;
    AnalysisResult recoverable_extension_used(DiagnosticId id, TokenIndex at,
                                              const char *argument = "");
    void defaulted_or_deleted_extension(FunctionDefinition definition);
    AnalysisResult extra_qualification(TokenIndex id);
    /* [impl.vcc] -Wlambda-escape (ext/vcc/lambda-escape.cpp) */
    bool captures_by_reference(sema::Class c) const;
    bool keeps_reference_closure(sema::Class c) const;
    bool is_reference_closure_type(QualifiedType t) const;
    void lambda_escapes(TokenIndex at, const char *how);
    void report_lambda_escapes();
    AnalysisResult member_declared_twice(SyntaxRef declaration, TokenIndex id);
    /* member declarations dropped as declared twice ([class.mem]/5,
       member_declared_twice) */
    OwnedArray<SyntaxRef> dropped_members;
    /* functions first declared by a friend definition with default
       arguments: no other declaration may follow ([dcl.fct.default]/4) */
    OwnedArray<sema::Function> friend_default_functions;
    /* [intro.compliance]: a violation clang diagnoses and recovers from,
       recorded on the declaration being analysed (declaration() judges it
       ill-formed, its entities declared): the analysis goes on, well-formed */
    /* [impl.clang] an access error ([class.access]) invalidates nothing:
       reported, the declaration goes on and is judged ill-formed at its end
       (well_formed, recovered); where it is not reported (a probe that
       asks for the result: a candidate's viability, a deduction, a trait's
       substitution), or no
       declaration is analysed, ill_formed */
    AnalysisResult access_error(TokenIndex at, const char *rule,
                                const char *subclause);
    AnalysisResult access_error(SyntaxRef at, const char *rule,
                                const char *subclause);
    AnalysisResult recovered_error_at(TokenIndex at, const char *rule,
                                      const char *subclause);
    void record_recovered_error();
    /* the recovered errors reported: a rule found again at the same token (a qualifier resolved once per
       candidate, an access check repeated by a later step) is one error */
    struct RecoveredError {
        TokenIndex at;
        const char *rule{};
    };
    OwnedArray<RecoveredError> recovered_errors;
    /* an explicit instantiation's instantiate: a specialization's
       ill-formed declaration is its error, not a deduction failure */
    bool explicitly_instantiating = false;
    void lambda_error_in_enclosing(SyntaxRef lambda);
    void charge_requester(SyntaxRef requester, size_t first_refusal);
    /* lookups at an instantiation that found only functions declared after
       the template, left to argument-dependent lookup (mutable: lookup is
       const) */
    mutable uint32_t horizon_hidden = 0;
    AnalysisResult extension_used(DiagnosticId id, TokenIndex at,
                                  const char *argument = "");

    /* [dcl.pre] */
    AnalysisResult empty_declaration(EmptyDeclaration n);
    AnalysisResult static_assert_declaration(StaticAssertDeclaration n);
    /* [dcl.typedef]/2: an alias-declaration's typedef-name */
    AnalysisResult alias_declaration(AliasDeclaration n);
    void lower_unnamed_class_alignment(QualifiedType type, uint64_t asked);
    /* ... what it declares (TypedefMeaning); may_define: not the
       declaration of a template, so it may define a class
       ([dcl.typedef]/2) */
    struct TypedefMeaning;
    Analysed<TypedefMeaning> alias_type(AliasDeclaration n,
                                        bool may_define = false);
    /* ... its alignment on the entity it declared: the typedef-name's, or
       the class's or enumeration's whose own name it redeclares
       ([dcl.typedef]/3) */
    void set_typedef_alignment(sema::Declared declared, uint32_t alignment);
    /* [ext:gnu_attributes] a type that a typedef-name gives a lower alignment than its own */
    struct LoweredAlignment {
        TypeIndex type;
        uint32_t alignment = 0;
    };
    OwnedArray<LoweredAlignment> lowered_alignments;
    void lower_alignment(QualifiedType type, uint32_t alignment);
    AnalysisResult typedef_name_alignment(SyntaxRef at, QualifiedType type,
                                          uint64_t asked, QualifiedType named,
                                          uint32_t inherited,
                                          uint32_t &alignment);
    /* [temp.pre], [temp.expl.spec], [temp.explicit], [temp.deduct.guide]
       (template/): the declarations of templates and of their
       specializations; no rules yet, each answers its subclause */
    AnalysisResult template_declaration(TemplateDeclaration t);
    AnalysisResult template_simple_declaration(TemplateDeclaration t,
                                               SimpleDeclaration s);
    /* [temp.fct]: a function template defined at namespace scope */
    void bind_specialization_parameters(sema::Scope e, uint32_t record,
                                        uint32_t index);
    AnalysisResult function_template_definition(SyntaxRef n,
                                                SyntaxRef definition);
    /* [temp.res]/6, /8: a template's definition checked before any
       instantiation (template/definition-check.cpp) */
    void definition_checks(SyntaxRef n, SyntaxRef declarator, SyntaxRef body,
                           sema::Scope parameter_scope,
                           uint32_t first_parameter, uint32_t count);
    void type_parameter_names(SyntaxRef head,
                              OwnedArray<uint32_t> &names) const;
    bool unparsed_template_checks(SyntaxRef n);
    void value_parameter_names(uint32_t first_parameter, uint32_t count,
                               OwnedArray<uint32_t> &value_parameters) const;
    bool spelled_once(uint32_t name);
    /* spelled_once's counts per identifier (0, 1, 2: twice or more) over
       the tokens before spelled_scanned */
    OwnedArray<uint8_t> spelled_counts;
    size_t spelled_scanned = 1;
    void undeclared_operands(SyntaxRef body);
    void undeclared_mem_initializer_ids(SyntaxRef body);
    void atomic_function_qualifiers(SyntaxRef members);
    /* [enum.udecl]/1: no using-enum-declaration in the template definition n
       names a dependent type, judged by the type the name resolves to
       (template/dependent-using-enum.cpp) */
    enum class UsingEnumDependence : uint8_t { No, Yes, Unknown };
    struct UsingEnumProbe;
    void dependent_using_enum(SyntaxRef n, sema::Scope parameters,
                              uint32_t injected, SyntaxRef base_clause);
    /* the tokens a template's definition reported an error at (those two
       functions): [impl.clang] not reported again by its instantiations */
    OwnedArray<TokenIndex> reported_definition_errors;
    bool reported_at_definition(TokenIndex t) const;
    bool names_current_instantiation(TokenIndex first, TokenIndex end,
                                     uint32_t name,
                                     const OwnedArray<uint32_t> &parameters);
    /* [basic.scope.pdecl]/7.2: the classes the elaborated-type-specifiers
       of a class template's member declarations declare in the namespace
       around it, at its definition */
    void template_member_elaborated_classes(SyntaxRef specifier,
                                            sema::Scope outer, uint32_t first,
                                            size_t parameter_count);
    void class_template_definition_checks(SyntaxRef n, SyntaxRef specifier,
                                          uint32_t name, sema::Scope outer,
                                          sema::Scope parameter_scope,
                                          uint32_t first, uint32_t count);
    bool ambiguous_injected_base(sema::Scope outer, SyntaxRef base_clause,
                                 SyntaxRef members, uint32_t name,
                                 const OwnedArray<uint32_t> &parameters);
    void dependent_allocation_size(SyntaxRef m,
                                   const OwnedArray<uint32_t> &type_parameters);
    /* the first parameters of allocation functions in class templates that
       dependent_allocation_size reported: instantiated, not again */
    OwnedArray<TokenIndex> dependent_allocation_errors;
    void
    dependent_function_parameters(SyntaxRef declarator, SyntaxRef body,
                                  const OwnedArray<uint32_t> &type_parameters,
                                  OwnedArray<uint32_t> &names) const;
    bool may_declare(SyntaxRef body, uint32_t name) const;
    void dependent_template_name_without_template(
        SyntaxRef body, const OwnedArray<uint32_t> &objects,
        const OwnedArray<uint32_t> &type_parameters);
    void nontype_parameter_value_uses(SyntaxRef body,
                                      const OwnedArray<uint32_t> &names);
    /* the template-ids under n that name one of the template
       template-parameters template_parameter_entities[first .. + count)
       with too few or too many arguments for its own parameters */
    void template_template_argument_counts(SyntaxRef n, uint32_t first,
                                           uint32_t count);
    void generic_lambdas_before_cxx14(SyntaxRef n);
    AnalysisResult explicit_specialization(ExplicitSpecialization n);
    AnalysisResult specialization_namespace(ExplicitSpecialization n);
    bool extraneous_template_headers(SyntaxElement n) const;
    AnalysisResult explicit_instantiation(ExplicitInstantiation n);
    AnalysisResult explicitly_instantiated_members(SyntaxRef n, sema::Class c);
    AnalysisResult explicitly_instantiated_member_classes(SyntaxRef n,
                                                          sema::Class c);
    void apply_instantiation_visibility(sema::Declared e, GnuFlags visibility);
    AnalysisResult explicitly_instantiate_class(SyntaxRef n, sema::Class c,
                                                bool extern_, uint32_t prior,
                                                GnuFlags visibility = {});
    AnalysisResult
    class_explicit_instantiation(SyntaxRef n, SyntaxRef id, bool extern_,
                                 Optional<sema::Scope> qualifier = {},
                                 GnuFlags visibility = {});
    AnalysisResult member_explicit_instantiation(SyntaxRef n,
                                                 SyntaxRef declaration,
                                                 uint32_t lead, bool extern_,
                                                 bool &of_template);
    AnalysisResult function_explicit_instantiation(SyntaxRef n,
                                                   SyntaxRef declaration,
                                                   uint32_t lead, bool extern_);
    /* whether the declarator may have a simple-template-id as its
       declarator-id */
    bool declarator_template_id = false;
    /* the declarator is an explicit specialization's or instantiation's,
       whose placeholder return type is its template's ([temp.expl.spec]) */
    bool specialization_declarator = false;
    /* the member function an explicit specialization being defined names
       ([temp.expl.spec]/1.3: most_constrained_of_type's), which the
       out-of-class definition then defines; 0 otherwise */
    Optional<sema::Declared> specialized_member;
    /* [temp.expl.spec]/16: the explicit specialization being analysed is
       the inner one of template<> template<> ... */
    bool nested_explicit_specialization = false;
    /* the class specialization a member class template's partial
       specialization, defined outside the class template
       (template<class T> template<class U> struct S<T>::X<U*> {...}),
       is analysed for: its nested-name-specifier names it */
    Optional<sema::Class> member_partial_class;
    AnalysisResult deduction_guide(DeductionGuide n);
    AnalysisResult deduction_guide(TemplateDeclaration t, DeductionGuide n);
    /* [over.match.class.deduct]/1.3: a guide declared with no template-head,
       a non-template function among the candidates ([over.match.best]/2.4) */
    AnalysisResult plain_deduction_guide(DeductionGuide n);
    AnalysisResult deduction_guide_candidate(TemplateDeclaration t,
                                             DeductionGuide n);
    /* the function type of a deduction-guide: its parameters returning the
       class template specialization it names (in the scope current) */
    AnalysisResult deduction_guide_type(SyntaxRef guide, QualifiedType &type);
    /* [over.match.class.deduct]/1.1: the implicit guides of the class
       template ct made from its constructors (once) */
    void implicit_deduction_guides(TemplateRef ct);
    bool copy_candidate_wins(TemplateRef ct, sema::Class argument_class);
    AnalysisResult implicit_guide_member(TemplateRef ct, SyntaxElement member);
    /* [over.match.class.deduct]/1, [dcl.type.class.deduct]/2: the class
       template specialization the placeholder for a deduced class type
       (the class template whose function_templates' index plus one is
       ct) names when initialized from the arguments of n, a postfix
       expression C(arguments) or C{arguments} */
    AnalysisResult
    deduced_class(SyntaxRef n, TemplateRef ct, Optional<sema::Declared> &c,
                  SyntaxElement lone_argument = {},
                  Optional<const ExpressionMeaning &> value = {});
    AnalysisResult simple_declaration(SyntaxRef n);
    AnalysisResult function_definition(FunctionDefinition definition);
    /* [dcl.link]: extern "C" or extern "C++", and the declarations in it */
    AnalysisResult linkage_specification(LinkageSpecification n);
    /* a declaration of the kinds analysis has (declaration's switch) */
    AnalysisResult declaration_by_kind(SyntaxRef n);
    /* [dcl.link]/5: the language linkage of the declarations analysed
       now: "C" (true) or "C++"; and whether the linkage-specification is
       the declaration's own, without braces ([dcl.link]/7) */
    bool c_language = false;
    bool linkage_without_braces = false;
    /* [dcl.link]/7: the next decl-specifier-seq analysed is that of a
       declaration directly contained in a linkage-specification without
       braces (decl_specifier_seq checks it and clears this) */
    bool linkage_direct_specifiers = false;
    AnalysisResult init_declarators(SyntaxRef declaration, SyntaxRef specifiers,
                                    bool definition);

    /* [ext:gnu_attributes] the GNU attributes written in one place: before a
       declaration and among its decl-specifiers (Specified), on a
       declarator (DeclaratorMeaning), or both (join_gnu_attributes) */
    struct GnuAttributeSet {
        /* aligned's strongest alignment, 0: none */
        uint64_t aligned = 0;
        GnuFlags gnu_flags;
        TokenIndex section = 0, abi_tag = 0;
        uint32_t gnu_priority = 0;
        Optional<sema::Function> gnu_cleanup;
        uint64_t nonnull_mask = 0;
        /* enable_if's conditions (enable_if_chains, plus one) */
        uint32_t enable_if = 0;
        /* mode (gnu_mode): the mode's identifier */
        TokenIndex mode = 0;
        /* vector_size's N, in bytes (gnu_vector_size), 0: none */
        uint64_t vector_bytes = 0;
        /* [ext:clang_ext_vector_type] taken where allowed: ext_vector_type(N)'s
           N, or the entity of the non-type template-parameter N names */
        ExtVectorAttribute ext_vector;
    };
    /* [dcl.spec]: what a decl-specifier-seq says */
    struct Specified : GnuAttributeSet {
        QualifiedType type;
        /* [dcl.type]/3: a defining-type-specifier that is not a
           cv-qualifier was there */
        bool has_type = false;
        bool typedef_ = false, static_ = false, extern_ = false,
             inline_ = false, constexpr_ = false, virtual_ = false;
        /* [ext:gnu_vector_size] vector_size within the
           decl-specifier-seq: of the type it names (decl_specifier_seq,
           which says it takes one) */
        bool vector_size_allowed = false;
        /* [dcl.constexpr]/2: consteval (constexpr_ too) */
        bool consteval_ = false;
        /* [diff.cpp14.dcl.dcl]/1: register */
        bool register_ = false;
        /* C++03's storage-class auto */
        bool auto_storage = false;
        /* [class.friend]: the friend specifier (only where friend_allowed) */
        bool friend_ = false;
        /* [dcl.stc]/8: mutable (only where mutable_allowed) */
        bool mutable_ = false;
        /* [ext:clang_c11_thread_local] _Thread_local (__declspec(thread)
           too) */
        bool c11_thread_local = false;
        /* (_Thread_local, __thread or thread_local written as a keyword) */
        bool thread_keyword = false;
        /* [dcl.stc]/1: thread_local (c11_thread_local too) */
        bool cxx_thread_local = false;
        /* [dcl.constinit]/1: constinit */
        bool constinit_ = false;
        /* [class.conv.fct]/2: explicit (only where explicit_allowed) */
        bool explicit_ = false;
        /* explicit ( value-dependent condition ): see entity */
        bool explicit_dependent = false;
        /* a class-specifier or elaborated-type-specifier was there: a
           declaration with no declarator declares the class
           ([dcl.pre]/5) */
        bool declares_class = false;
        /* ... and it was an enum-specifier */
        bool declares_enumeration = false;
        /* [dcl.align]/5: the strongest alignas before the
           decl-specifier-seq, 0 if none */
        uint64_t alignas_lead = 0;
        /* [ext:gnu_attributes] the alignment a typedef-name among the
           type-specifiers was declared with (aligned), 0 if none: a
           declared object or member of that type, not a pointer to it,
           is aligned so (the type table has no type for the name) */
        uint32_t typedef_aligned = 0;
        /* [ext:clang_nullability] a _Nonnull, _Nullable ... among the
           decl-specifiers: it moves to a pointer declarator, and is an
           error on a typedef-name of another type */
        bool nullability = false;
    };
    /* [dcl.typedef]: what a typedef-name's declaration declares, analysed
       once: its identifier, its type and the alignment its attributes ask
       for.  A typedef specifier's declarator (typedef_declarator), an
       alias-declaration (alias_type, [dcl.typedef]/2) or a using typename
       in a class ([namespace.udecl]/10) */
    struct TypedefMeaning {
        TokenIndex name;
        QualifiedType type;
        /* 0: the type's own */
        uint32_t alignment = 0;
        /* as a typedef's decl-specifier-seq would give them */
        Specified specifiers() const
        {
            Specified s;
            s.typedef_ = true;
            s.type = type;
            s.has_type = true;
            return s;
        }
    };
    /* [dcl.typedef]/1: the TypedefMeaning of a typedef specifier's
       declarator, the specifiers and declarator already joined */
    Analysed<TypedefMeaning>
    typedef_declarator(SyntaxRef declaration, TokenIndex id, QualifiedType type,
                       const Specified &s, uint64_t aligned);
    /* the alignment of s.typedef_aligned that applies to declared, the
       type a declarator made of s.type (arrays keep it, a pointer,
       reference or function does not) */
    uint32_t typedef_alignment_of(const Specified &s,
                                  QualifiedType declared) const;
    /* [dcl.typedef]: a typedef-name name of scope for type, declared and
       bound there */
    sema::Typedef make_typedef_name(sema::Scope scope, uint32_t name,
                                    QualifiedType type);
    AnalysisResult decl_specifier_seq(SyntaxRef seq, Specified &s,
                                      bool parameter);
    /* [temp.explicit], [temp.expl.spec]: the function template's
       specialization a declaration of one declarator names (its
       instantiation record, which an explicit specialization makes);
       its decl-specifier-seq's meaning in s */
    AnalysisResult named_specialization(SyntaxRef n, SyntaxRef declaration,
                                        uint32_t lead, bool specialization,
                                        bool extern_, Specified &s,
                                        uint32_t &index,
                                        Optional<sema::Class> friend_of = {});
    /* [dcl.type.simple] Table 14: the type of the simple-type-specifier
       keywords of a decl-specifier-seq */
    struct SimpleTypeKeywords {
        unsigned signed_ = 0, unsigned_ = 0, short_ = 0, long_ = 0, char_ = 0,
                 int_ = 0, double_ = 0, alone = 0, int128 = 0, float128 = 0,
                 complex = 0, float16 = 0, bfloat16 = 0;
        FundamentalType alone_type = FundamentalType::None;
        TokenIndex first = 0;
    };
    AnalysisResult simple_type(SyntaxRef seq, const SimpleTypeKeywords &k,
                               TypeIndex &type);
    AnalysisResult complex_type(SyntaxRef seq, const SimpleTypeKeywords &k,
                                unsigned keywords, TypeIndex &type);

    /* std::type_info as the first typeid expression found it */
    Optional<sema::Class> typeid_class;

    /* [dcl.meaning]: the type a declarator gives its declarator-id */
    struct DeclaratorMeaning : GnuAttributeSet {
        bool has_id = false;
        TokenIndex id = 0;
        /* a reference the declarator made, rather than a typedef-name's
           ([dcl.ref]/5 and /6) */
        bool reference_made = false;
        /* a qualified-id's class: [dcl.meaning]/1 the declarator declares
           a member of it again (a definition outside the class) */
        sema::Scope qualifier;
        /* ... or its namespace (0: the global one): a member of it
           declared again outside it ([namespace.memdef]/2) */
        bool qualified_namespace = false;
        sema::Scope namespace_qualifier;
        /* [dcl.align]/1: an alignas after the declarator-id appertains to
           the entity; declare_with_initializer allows it (alignas_allowed)
           and checks what it appertains to (alignas_suffix) */
        bool alignas_allowed = false;
        bool alignas_suffix = false;
        /* a standard noreturn after the declarator-id ([dcl.attr.noreturn]/1):
           the declared entity must be a function */
        TokenIndex noreturn_suffix = 0;
        uint64_t alignas_suffix_value = 0;
        /* [ext:gnu_asm_labels] the asm label's string-literal, 0 if none */
        TokenIndex asm_label = 0;
        /* the declarator-id is ~ class-name: a destructor ([class.dtor]/1) */
        bool destructor = false;
        /* the declarator-id is an operator-function-id ([over.oper]/1) */
        bool operator_function = false;
        PreprocessingOpOrPunc implemented = {};
        AllocationFunction allocation = AllocationFunction::None;
        /* the declarator-id is a literal-operator-id ([over.literal]) */
        bool literal_operator = false;
        /* ... or a conversion-function-id ([class.conv.fct]) */
        bool conversion_function = false;
        /* the declarator-id is a simple-template-id (declarator_template_id
           allows it): an explicit specialization's or instantiation's */
        SyntaxRef template_id;
        /* [except.spec]/1: the exception specification of the function
           the declarator declares (the last function declarator analysed,
           the one of the declarator-id) */
        ExceptionSpecification exceptions;
        /* [dcl.fct]/21: the declarator-id (or the abstract declarator)
           has an ellipsis: a function parameter pack (pack_declarator
           allows it) */
        TokenIndex pack = 0;
    };
    /* the member a member explicit instantiation names (a destructor, a
       constructor, a static data member or a member function of class c),
       0 if none */
    Optional<sema::Declared> explicit_instantiation_target(
        const Entity &c, const DeclaratorMeaning &m, QualifiedType type,
        Qualifiers cv, RefQualifier ref, bool has_specifiers, bool variable);
    /* [dcl.fct]/2: noptr-declarator parameters-and-qualifiers
       trailing-return-type (placeholder-type-specifier.cpp) */
    AnalysisResult trailing_return(SyntaxRef declaration, SyntaxRef n,
                                   QualifiedType &type, DeclaratorMeaning &m);
    bool pack_declarator = false;
    /* a non-type template parameter's declarator: [impl.clang] no array
       bound in it may be variable ("non-type template parameter of
       variably modified type") */
    bool template_parameter_declarator = false;
    /* analysing a parameter-declaration's decl-specifier-seq */
    bool parameter_specifiers = false;
    /* a type-id T ... is a pack expansion's pattern T */
    bool type_id_expansion = false;
    /* [temp.variadic]/5: whether the parameter-declaration d is a pack
       expansion of an instantiation's packs: its ellipsis and the packs'
       length (ellipsis 0: it is not); last: it may be one */
    AnalysisResult parameter_pack_expansion(SyntaxRef d, bool last,
                                            uint32_t &elements,
                                            TokenIndex &ellipsis);
    bool depends_on_template_parameter(QualifiedType t) const;
    /* the template parameters a pack pattern's structured type names
       through references, pointers, cv and array element and bound; false
       when it names another kind of type or a non-pack parameter */
    bool pack_pattern_parameters(QualifiedType t,
                                 OwnedArray<sema::Declared> &out,
                                 uint32_t depth = 0) const;
    /* whether a type is made of a template-parameter type at position from
       or after */
    bool depends_on_parameter_from(QualifiedType t, uint64_t from) const;
    /* [temp.deduct.type]/4-8: whether t contains any template-parameter at
       position from or after in a deduced context */
    bool deduces_parameter_from(QualifiedType t, uint64_t from) const;
    /* the ellipsis of the last parameter-declaration's declarator, if it
       declares a function parameter pack, else 0 */
    TokenIndex declared_pack = 0;
    /* [except.spec]/8, /12: a destructor's or deallocation function's type
       non-throwing without a noexcept-specifier */
    void implicitly_non_throwing(DeclaratorMeaning &m, QualifiedType &type);
    AnalysisResult declarator(SyntaxRef declaration, SyntaxElement d,
                              QualifiedType &type, DeclaratorMeaning &m);
    TokenIndex declarator_id(SyntaxElement d) const;
    /* [dcl.meaning]/1: the nested-name-specifier of a qualified
       declarator-id: the class or namespace whose member is declared */
    AnalysisResult declarator_qualifier(SyntaxRef nested, DeclaratorMeaning &m);
    bool qualified_or_qualifier(TokenIndex t, TokenIndex first,
                                TokenIndex end) const;
    bool qualified_operator(TokenIndex first, TokenIndex t) const;
    void hold_names(SyntaxRef declaration);
    void hold_enum_name(SyntaxRef declaration);
    /* e was just held by the declaration being analysed (a template's:
       held_by_template): that declaration gives it its reason when it is
       refused */
    void note_held(sema::Declared e);
    void note_unknown_scope(sema::Scope scope);
    sema::DeclaredDeclaration make_held_name(uint32_t name, sema::Scope scope);
    bool declared_by(sema::Declared e, SyntaxRef node) const;
    AnalysisResult declare_local(SyntaxRef declaration, TokenIndex id,
                                 Entity::Kind kind, QualifiedType type,
                                 const Specified &s,
                                 Optional<sema::Declared> &declared_entity);
    /* [basic.lookup.unqual]/1: the entity an unqualified name finds from
       the current scope out, 0 if none or if what it finds is not one
       entity analysis has (lookup_unqualified says which) */
    Optional<sema::Declared> lookup(uint32_t name) const;
    /* ---- name lookup ([basic.lookup], basic/name-lookup.cpp) ---- */
    /* which declarations a lookup considers */
    /* what a lookup found */
    struct LookupResult {
        /* the entity the name denotes, 0 if there is none or more than
           one */
        Optional<sema::Declared> entity;
        /* the scope the name was found bound in: a using-declaration's,
           not the scope of the entity it names */
        sema::Scope found_in;
        /* [class.member.lookup]: of a class member, the scope whose binding
           of the name lookup selected (found_in.bound's key; for a name a
           using-declaration introduced the class of the declaration):
           bound_in->binding(name) is that binding, with the access the
           declaration gave it ([namespace.udecl]/19) */
        Optional<sema::Scope> bound_in;
        Optional<sema::Scope> reachable_in;
        /* a declaration analysis did not follow has the name (hold_names),
           or the declarations found are functions of more than one
           namespace (an overload set): nothing is concluded */
        bool unknown = false;
        /* [namespace.udir]/6: (a note) "If name lookup finds a declaration for
           a name in two different namespaces, and the declarations do not
           declare the same entity and do not declare functions or function
           templates, the use of the name is ill-formed";
           [class.member.lookup]/6 for a class */
        bool ambiguous = false;
        /* unknown: the first name found that analysis kept with no entity
           (kind none) */
        Optional<sema::Declared> unknown_entity;
        /* unknown with no entity: the subclause whose rules would tell
           (an unknown scope's refused declaration, [temp.dep], ...) */
        const char *unknown_because = "";
        EntityDetails::HeldCause unknown_by = EntityDetails::HeldCause::Refused;
        /* the functions found include ones declared after the template
           being instantiated, which the caller leaves out of what
           unqualified lookup found ([temp.res]/10; only for a caller that
           collects the names) */
        bool past_horizon = false;
        /* (with unknown) only a variable or type declared after the
           template being instantiated, in the namespace where it is found
           and none around it, has the name: [temp.res]/10 */
        bool declared_late = false;
        /* [class.access.base]/5: the class whose scope's lookup found
           it (its naming class), 0 for a namespace or block scope; last,
           in the padding after the flags, so that the struct stays 32
           bytes (it is on the stack in each nested instantiation) */
        Optional<sema::Declared> naming_class;
    };
    /* the subclause an unsupported use of the name found as r (not
       known, kind none) waits for: [temp.names] for a template's name,
       else otherwise */
    const char *unknown_name_subclause(Optional<sema::Declared> e,
                                       const char *otherwise) const;
    const char *unknown_name_subclause(const LookupResult &r,
                                       const char *otherwise) const;
    void mark_unknown(
        LookupResult &r, const char *because,
        EntityDetails::HeldCause by = EntityDetails::HeldCause::Refused) const;
    /* the refusal at t names the name it could not resolve and why:
       held by a declaration ill-formed or not parsed, in a scope with
       names analysis did not follow, or in no scope */
    void name_lookup_detail(TokenIndex t, const LookupResult &found);
    bool constexpr_member_redeclaration(const DeclaratorMeaning &m) const;
    /* a constexpr declaration of a static data member whose in-class
       declaration has its initializer: it needs none of its own */
    bool member_initialized_in_class(const DeclaratorMeaning &m) const;
    void template_name_detail(TokenIndex t, const LookupResult &found,
                              Optional<sema::Declared> named_declared);
    void name_held_detail(TokenIndex t, EntityDetails::HeldCause by);
    const char *unknown_scope_subclause(sema::Scope s) const;
    LookupResult lookup_unqualified(uint32_t name, LookupFilter filter) const;
    LookupResult lookup_unqualified_chain(uint32_t name,
                                          LookupFilter filter) const;
    /* [impl.clang] the class a friend declaration with a namespace-qualified
       declarator-id is in: what follows the declarator-id and is not
       found from the namespace is looked up there */
    Optional<sema::Scope> friend_lookup_class;
    /* new_type_id met an array new-declarator with no bound */
    bool new_bound_omitted = false;
    /* [impl.clang] the class whose scope an
       unqualified lookup of swap_hack_name skips: a std class's member swap,
       in its own exception specification */
    Optional<sema::Class> swap_hack_class;
    uint32_t swap_hack_name = 0;
    LookupResult unqualified_found(uint32_t name, LookupFilter filter) const;
    LookupResult qualified_found(sema::Scope scope, uint32_t name,
                                 LookupFilter filter) const;
    void note_visibility(Optional<sema::Declared> found, uint32_t name,
                         Optional<sema::Declared> from_declared) const;
    /* a name of another namespace reached from `from`: a using-declaration
       or directive the file includes made it visible */
    void note_binding(Optional<sema::Declared> found_declared, uint32_t name,
                      Optional<sema::Declared> from_declared) const;
    /* each namespace-scope using-declarator's name, for note_binding */
    struct UsingSite {
        uint32_t name = 0;
        SourceLocation location = 0;
    };
    OwnedArray<UsingSite> using_sites;
    bool declaration_visible(sema::Declared declared) const;
    void note_hidden(Optional<sema::Declared> e) const;
    bool in_hidden_code() const;
    void note_chosen(Optional<sema::Declared> e) const;
    /* by class: where its definition is, 0 for none recorded */
    OwnedArray<SourceLocation, EntityIndex> class_definitions;
    /* the declarations of a class that declare it again (class C;), which
       its chain does not keep: note_visibility counts them */
    struct Redeclaration {
        Optional<sema::Declared> entity;
        SourceLocation location = 0;
    };
    OwnedArray<Redeclaration> redeclarations;
    /* the unit's own source is analysed: lookups are the compiler's */
    bool finishing = false;
    /* a member definition of a class template that names the template's
       parameters otherwise than the class, instantiated for specialization
       member_of: within definition, names holds the definition's own
       parameter names ([temp.local]/1, [basic.scope.temp]), found before
       the class's, which the specialization's scope binds */
    struct RenamedMemberDefinition {
        SyntaxRef definition = 0;
        EntityIndex member_of = 0, names = 0;
        uint32_t class_parameters = 0, parameter_count = 0;
    };
    OwnedArray<RenamedMemberDefinition> renamed_member_definitions;
    /* ... by member_of */
    mutable RecordChains renamed_by_class;
    Optional<sema::Declared> renamed_parameter(Optional<sema::Class> s_class,
                                               uint32_t name,
                                               LookupFilter filter) const;
    /* when set, lookup_unqualified appends the declarations it finds in
       namespaces: the overload set of functions of several */
    mutable Optional<OwnedArray<sema::Declared> &> collected_names;
    bool functions_of_several_namespaces(
        const LookupResult &found,
        const OwnedArray<sema::Declared> &declared) const;
    /* [namespace.udir]/6: template_call's further non-template candidates,
       found in other namespaces than its template */
    OwnedArray<sema::Function> using_directive_functions;
    /* [namespace.qual]/2: the further functions a qualified callee's
       lookup found in other namespaces than the one it names */
    OwnedArray<sema::Function> qualified_callee_functions;
    /* [impl.clang] a using-declaration names a function as declared at
       its point: the number of default arguments a function had when a
       using-declaration in scope introduced it, which a call through that
       scope's name sees (a later redeclaration's are not; [namespace.udecl]
       /11 would see them, CWG 1) */
    struct UsingDefaultsView {
        Optional<sema::Declared> function;
        Optional<sema::Scope> scope;
        uint32_t seen = 0;
    };
    OwnedArray<UsingDefaultsView> using_default_views;
    void record_using_defaults(sema::Function e, sema::Scope from,
                               uint32_t name);
    /* the scope a callee's name was found in through a using-declaration,
       while the call is analysed */
    Optional<sema::Declared> callee_using_scope;
    bool callee_through_using = false;
    /* ... the function (the first of its overloads) the callee's own
       lookup found */
    Optional<sema::Declared> callee_found;
    bool callee_using_scope_of(SyntaxElement callee,
                               Optional<sema::Declared> &scope,
                               Optional<sema::Declared> &found) const;
    /* f is among the functions the callee's own lookup found */
    bool among_found(sema::Function f) const;
    uint32_t visible_default_arguments(sema::Function f) const;
    /* whether a call cannot tell which of f's default arguments it sees:
       its own are not known, or a using-declaration saw fewer and the
       call found f another way than by its callee's lookup */
    bool defaults_unknown_here(sema::Function f) const;
    /* ... for an unqualified callee that ordinary lookup does not find,
       f found by argument-dependent lookup: the default arguments it
       has there, false if they are not known */
    bool argument_dependent_defaults(SyntaxRef call, sema::Function f,
                                     const OwnedArray<ExpressionMeaning> &early,
                                     size_t &defaults) const;
    /* [temp.deduct.call]/6: the template name of a call argument's
       template-id, and whether its analysis found it naming several
       specializations (an overload set) */
    TokenIndex several_specializations_at;
    bool several_specializations_seen = false;
    /* [namespace.qual]/2: the name looked up in the namespace n (0: the
       global namespace) */
    LookupResult lookup_in_namespace(sema::Scope n, uint32_t name,
                                     LookupFilter filter) const;
    /* [basic.lookup.qual]: the name looked up in the scope a
       nested-name-specifier nominates */
    LookupResult lookup_qualified(sema::Scope scope, uint32_t name,
                                  LookupFilter filter) const;
    /* the entity name is bound to in scope itself, as the filter sees
       it: none if there is no such */
    Optional<sema::Declared> declared_in(sema::Scope scope, uint32_t name,
                                         LookupFilter filter) const;
    /* one more declaration found for a name: r's entity if it is the same
       entity or the first, else ambiguous or unknown */
    bool all_past_horizon(sema::Declared e) const;
    bool declared_around(sema::Scope space, uint32_t name) const;
    bool named_by_elaborated_specifier(uint32_t name, TokenIndex end) const;
    /* named_by_elaborated_specifier's index: per name, the first token
       (plus one) of such a specifier, among the tokens before
       elaborated_scanned */
    mutable OwnedArray<uint32_t> elaborated_first;
    mutable TokenIndex elaborated_scanned{1u};
    void found_also(LookupResult &r, sema::Declared e, sema::Scope in) const;
    /* [basic.lookup.argdep]: the functions named name in the namespaces
       associated with arguments of these types, added to found (each
       once); false if one of those namespaces has a declaration of the
       name that analysis did not follow.  The function templates found
       (their held names, each once) go to templates; without it a
       function template is one analysis did not follow too */
    bool argument_dependent_lookup(
        uint32_t name, const OwnedArray<QualifiedType> &arguments,
        OwnedArray<sema::Function> &found,
        Optional<sema::Declared> known_declared = {},
        Optional<OwnedArray<sema::Declared> &> templates = {},
        Optional<Optional<sema::Declared> &> held_by = {}) const;
    /* [basic.lookup.argdep]/2: the associated classes and namespaces of
       arguments of these types, with the inline namespaces /2 adds; false
       as associated_with */
    bool associated_namespaces(const OwnedArray<QualifiedType> &arguments,
                               OwnedArray<sema::Class> &classes,
                               OwnedArray<sema::Scope> &namespaces) const;
    /* [basic.lookup.argdep]/2: the associated entities (classes) and
       namespaces of the type t, added to the sets; false if a class of it
       is one analysis did not follow.  A class not complete is defined
       only when complete is set: not one met as a template argument */
    bool associated_with(QualifiedType t, OwnedArray<sema::Class> &classes,
                         OwnedArray<sema::Scope> &namespaces,
                         bool complete = true) const;
    /* [basic.scope.namespace]: whether s is a namespace (0: the global
       one), and the innermost namespace that encloses the scope s */
    bool is_namespace(Optional<sema::Declared> s) const;
    /* whether analysis is at block scope (in a function's body or its
       parameters) */
    bool at_block_scope() const
    {
        return !is_namespace(declared_or_none(current_scope)) &&
               current_scope != template_member_scope;
    }
    /* define_template_member's scope of the template-parameters' names,
       which stands for the class template's namespace */
    EntityIndex template_member_scope = 0;
    /* [namespace.memdef]/3: whether the entity e, a member of namespace n or
       of an inline namespace n contains (transitively), is declared in
       scope (a specialization of a template is declared there) */
    bool declared_in_scope_of(sema::Declared e, sema::Scope scope) const;
    /* [namespace.udir]/2: "the nearest enclosing namespace which contains
       both the using-directive and the nominated namespace" */
    sema::Scope common_namespace(sema::Scope a, sema::Scope b) const;
    /* record a use of a name lookup resolved (name_uses) */
    void used(TokenIndex at, std::same_as<EntityIndex> auto e)
    {
        used(at, declared_or_none(e));
    }
    void used(TokenIndex at, Optional<sema::Declared> e)
    {
        NameUse u;
        u.at = at;
        u.entity = e;
        u.declaration = current_declaration;
        note_use_of(at);
        name_uses.append(u);
    }
    /* the index in name_uses of the last use recorded at token at, or
       name_uses.size() if there is none: what resolve_call claims for the
       function it chooses.  latest_use_of_token remembers, per token, the
       index of the last use appended there; when that use has been
       dropped since (name_uses resized back) the uses are searched */
    size_t latest_use(TokenIndex at) const
    {
        size_t t = at.index();
        if (t < latest_use_of_token.size()) {
            uint32_t k = latest_use_of_token[t];
            if (k == UINT32_MAX)
                return name_uses.size();
            /* every use appended at the token sets k, so a use there
               that is still kept is the last; a dropped one's index may
               hold another token's use since: then the uses are searched */
            if (k < name_uses.size() && name_uses[k].at == at)
                return k;
        }
        for (size_t i = name_uses.size(); i-- > 0;)
            if (name_uses[i].at == at)
                return i;
        return name_uses.size();
    }
    OwnedArray<uint32_t> latest_use_of_token;
    /* latest_use_of_token: a use is about to be appended at token at */
    void note_use_of(TokenIndex at)
    {
        size_t t = at.index();
        if (t >= latest_use_of_token.size()) {
            size_t was = latest_use_of_token.size();
            size_t grown = was * 2;
            if (grown < t + 1)
                grown = t + 1024;
            latest_use_of_token.resize(grown);
            for (size_t i = was; i < grown; i++)
                latest_use_of_token[i] = UINT32_MAX;
        }
        latest_use_of_token[t] = name_uses.size();
    }
    /* [basic.link]/7: a function declared in a block, or a variable
       declared there with extern: the member of the innermost enclosing
       namespace it declares */
    AnalysisResult declare_in_block_with_linkage(
        SyntaxRef declaration, TokenIndex id, Entity::Kind kind,
        QualifiedType type, const Specified &s,
        const ExceptionSpecification &exceptions, bool initialized,
        Optional<sema::Declared> &declared_entity);
    /* [basic.link]/7: the functions and variables declared only in
       blocks: members of their namespaces whose names are not bound
       there */
    OwnedArray<sema::Declared> block_declared;
    /* [expr.typeid]/1: the object typeid of the static type names, made
       once per type: a variable of type const info, whose symbol the
       ABI names _ZTI <type> ([abi:mangling-special-vtables]) */
    OwnedArray<sema::Variable> typeid_objects;
    /* [temp.param]/8: the template parameter objects, one per type and
       value (template-parameter-object.cpp) */
    OwnedArray<sema::Variable> parameter_objects;
    Optional<sema::Variable> typeid_object(QualifiedType type,
                                           sema::Class info);
    /* [class.friend]/1: a class's friends.  A friend class not declared
       yet ([namespace.memdef]/3: the elaborated-type-specifier declares it
       in the innermost enclosing namespace, where ordinary lookup does
       not find it) is the class of that name and scope declared later
       (befriended 0); a function first declared by a friend declaration
       is in block_declared, unbound in its namespace until declared
       there, and found by argument-dependent lookup through the
       granting class ([basic.lookup.argdep]/4.3) */
    struct FriendRecord {
        sema::Class granting;
        Optional<sema::Declared> befriended;
        Optional<sema::Scope> scope;
        uint32_t name = 0;
        /* [temp.friend]/1: a function template (its entity) all of whose
           specializations are friends */
        Optional<sema::Declared> template_entity;
    };
    /* a parameter with pass_object_size was analysed since the last
       function declaration took its flags */
    bool pass_object_size_seen = false;
    /* how many parameters with noescape were analysed: a function type
       written with one is refused, as is the type of a function declared
       with one ([impl.clang]: noescape is part of it, U8noescape) */
    uint32_t noescape_parameters = 0;
    bool names_noescape(TokenIndex first, TokenIndex end) const;
    OwnedArray<FriendRecord> friends;
    /* a member function that a using-declaration in class c made more
       accessible than it is declared ([namespace.udecl]/19) */
    struct UsingAccess {
        sema::Declared member;
        sema::Class c;
        Access access = Access::Public;
    };
    OwnedArray<UsingAccess> using_accesses;
    /* a base's conversion function that a using-declaration in class c
       names: a declaration of c's for [class.member.lookup], hiding the
       other bases' to the same type */
    struct UsingConversion {
        sema::Declared member;
        sema::Class c;
    };
    OwnedArray<UsingConversion> using_conversions;
    /* function_template_definition: the function_templates index plus one
       of the template its last declaration declared or redeclared */
    TemplateRef last_function_template;
    enum class CopyKind : uint8_t { None, Copy, Move };
    CopyKind copy_parameter(sema::Class k, QualifiedType function) const;
    bool implicitly_declares(sema::Class k, bool destructor, bool assignment,
                             QualifiedType type);
    AnalysisResult friend_specialization(sema::Class c, SyntaxRef n,
                                         uint32_t lead);
    AnalysisResult friend_member_function(sema::Class c, SyntaxRef n,
                                          const DeclaratorMeaning &m,
                                          QualifiedType type, bool no_type,
                                          bool is_constexpr);
    AnalysisResult friend_function_template(sema::Class c,
                                            TemplateDeclaration n,
                                            SyntaxRef inner);
    AnalysisResult friend_class_template(sema::Class c, TemplateDeclaration n,
                                         SyntaxElement seq);
    /* [temp.friend]/4: a friend declaration of a member of a dependent
       type, C = A<args>: resolved per specialization of A
       (template/friend-template.cpp).  C's arguments in terms of the
       friend's template parameters are template_arguments[first_pattern
       .. + pattern_count), the parameters
       template_parameter_entities[first_parameter .. + parameter_count) */
    struct MemberFriend {
        sema::Class granting;
        Optional<sema::Declared> template_entity;
        TemplateDeclaration declaration;
        /* the elaborated-type-specifier, or the function's
           member-declaration */
        SyntaxElement member;
        uint32_t first_parameter = 0, parameter_count = 0;
        uint32_t first_pattern = 0, pattern_count = 0;
    };
    OwnedArray<MemberFriend> member_friends;
    AnalysisResult dependent_member_friend(sema::Class c, TemplateDeclaration n,
                                           SyntaxElement declaration,
                                           SyntaxElement id);
    void member_friends_of(sema::Class s, bool complete);
    /* function_template_definition declares a new template whatever the
       namespace has ([temp.friend]/9) */
    bool distinct_friend_template = false;
    bool constraint_names_enclosing_parameter(sema::Class c,
                                              TemplateDeclaration n) const;
    void befriend_member(uint32_t k, sema::Class s);
    bool redeclares_member_class(SyntaxElement elaborated, sema::Class s);
    Optional<sema::Function> redeclared_member_function(SyntaxElement inner,
                                                        sema::Class s);
    AnalysisResult friend_member_template(sema::Class c, TemplateDeclaration n,
                                          SyntaxElement elaborated);
    AnalysisResult qualified_friend_class_template(sema::Class c,
                                                   TemplateDeclaration n,
                                                   SyntaxElement elaborated);
    AnalysisResult friend_member_declaration(sema::Class c,
                                             MemberSimpleDeclaration d,
                                             OwnedArray<SyntaxRef> &bodies);
    AnalysisResult friend_declaration(sema::Class c, SyntaxRef n,
                                      OwnedArray<SyntaxRef> &bodies);
    AnalysisResult friend_type(sema::Class c, SyntaxRef n, SyntaxElement seq);
    AnalysisResult friend_elaborated_class(sema::Class c, SyntaxRef n,
                                           SyntaxElement type);
    void befriend(sema::Class c, sema::Declared e);
    void befriend_by_name(sema::Class c, sema::Scope scope, uint32_t name);
    void befriend_template(sema::Class c, sema::Declared t);
    /* [impl.clang] a friend declaration naming a closure type's member is
       an error, and its friendship granted all the same: of the call
       operator, when the declaration names it */
    AnalysisResult closure_member_friend(SyntaxRef n, sema::Class c,
                                         sema::Class closure);
    /* [class.local]: the block scope around class c, 0 if it is not a
       local class or nested in one */
    Optional<sema::Scope> local_scope_of(sema::Class c) const;
    /* the last function of the set from first on, of those of the class or
       namespace of, if given (a base's follow a class's own); 0 is the
       global namespace, so any_scope is none */
    static constexpr EntityIndex any_scope{UINT32_MAX};
    /* the scopes whose access rights the code being analysed has: the
       function, the class being defined, the current scope when it is no
       namespace, the access class, and with default_argument the function
       whose default argument it is; a namespace for an absent one */
    std::array<sema::Scope, 5> access_start_scopes(bool default_argument) const;
    sema::Function last_overload(Optional<sema::Function> first_function,
                                 Optional<sema::Scope> of_scope = {}) const;
    /* f is a function with the parameter-type-list of type */
    bool same_signature(sema::Function f, QualifiedType type) const;
    /* class c's constructor with type's parameters, 0 if none */
    Optional<sema::Function>
    constructor_with_parameters(sema::Class c, QualifiedType type) const;
    /* the non-template function with type's parameters of the name that
       function templates hold ([temp.over]/1), 0 if none */
    Optional<sema::Function>
    function_beside_template(sema::Declared name_declared, QualifiedType type,
                             Optional<sema::Scope> scope_scope = {}) const;
    Optional<sema::Function> linked_function(Optional<sema::Function> first,
                                             sema::Scope space, uint32_t name,
                                             QualifiedType type,
                                             bool enable_if) const;
    void declare_name(SyntaxRef declaration, sema::Declared entity,
                      TokenIndex id, QualifiedType type, bool claimable,
                      SyntaxRef outermost = {});
    AnalysisResult redeclares(SyntaxRef declaration, TokenIndex id,
                              sema::Declared prior, Entity::Kind kind,
                              QualifiedType &type,
                              const ExceptionSpecification &exceptions,
                              bool constexpr_specified);
    AnalysisResult defines_member(SyntaxRef declaration, TokenIndex id,
                                  sema::Function e,
                                  ExceptionSpecification exceptions,
                                  bool constexpr_specified,
                                  bool inline_specified);
    Optional<sema::Function> overload_with_parameters(sema::Declared first,
                                                      QualifiedType type) const;
    AnalysisResult befriend_function(sema::Class c, SyntaxRef n,
                                     sema::Function f, const Specified &s,
                                     const DeclaratorMeaning &m, bool defines,
                                     OwnedArray<SyntaxRef> &bodies);
    struct ParameterMeaning;
    AnalysisResult constrained_friend_function(
        sema::Class c, SyntaxRef n, const DeclaratorMeaning &m,
        QualifiedType type, const Specified &s, SyntaxElement requires_clause,
        OwnedArray<SyntaxRef> &bodies,
        const OwnedArray<ParameterMeaning> &defaulted);
    AnalysisResult local_friend_function(sema::Class c, SyntaxRef n,
                                         const DeclaratorMeaning &m,
                                         QualifiedType type);
    AnalysisResult qualified_friend_function(sema::Class c, SyntaxRef n,
                                             const DeclaratorMeaning &m,
                                             QualifiedType type);
    AnalysisResult friend_function(sema::Class c, SyntaxRef n,
                                   OwnedArray<SyntaxRef> &bodies);
    /* [class.friend]/6: the functions friend declarations define */
    struct FriendDefinition {
        SyntaxRef definition = 0;
        sema::Function function;
        sema::Class granting;
    };
    OwnedArray<FriendDefinition> friend_definitions;
    /* [dcl.link]/6: a function with C language linkage defined in a
       namespace other than its first declaration's: the namespace its
       body looks names up in (function, then namespace) */
    OwnedArray<EntityIndex> c_linkage_definition_scopes;
    Optional<sema::Function> friend_defined_by(SyntaxRef n,
                                               sema::Class c) const;
    /* f is already defined by the friend definition n of another class
       than c (the one class template's, instantiated twice) */
    bool defined_again_by_friend(sema::Function f, SyntaxRef n,
                                 sema::Class c) const;
    /* the scope unqualified lookup goes to after s: its enclosing one, or
       for a friend function defined in a class, the class
       ([basic.lookup.unqual]/1) */
    sema::Scope lexical_parent(sema::Declared s) const;
    /* [class.compare.default]: = default; the class of the defaulted
       comparison function whose body function_body makes */
    /* records on c that f, its operator== , is defaulted */
    void note_defaulted_equality(sema::Class c, sema::Function f);
    /* [ext:clang_type_traits] __is_trivially_equality_comparable of a
       class: false when the analysis cannot tell */
    bool trivially_equality_comparable_class(sema::Class c, bool &answer);
    bool defaulted_equality_subobjects(sema::Class c, bool &answer);
    bool defaulted_equality_declared(sema::Class c, uint32_t name,
                                     QualifiedType type);
    bool reference_or_variant_member(sema::Class c);
    bool defaulted_member_equality(sema::Class c, SyntaxElement d,
                                   const Specified &s);
    bool comparison_operator_name(uint32_t name);
    bool relational_operator_name(uint32_t name);
    const char *defaulted_comparison_misfit(sema::Class c, uint32_t name,
                                            QualifiedType type, bool member,
                                            Qualifiers cv, RefQualifier ref);
    Optional<sema::Class> defaulted_comparison;
    /* the instantiations made before the explicit specialization being
       declared */
    size_t instantiated_before_specialization = 0;
    bool cannot_throw_comparison(sema::Class c);
    bool declared_constexpr = false;
    AnalysisResult constexpr_compatible(SyntaxRef n, bool compatible);
    AnalysisResult defaulted_secondary(TokenIndex at,
                                       const OwnedArray<uint32_t> &parameters,
                                       bool of_class, SemanticIndex &block);
    AnalysisResult
    compare_subobjects(TokenIndex at, QualifiedType type, ExpressionMeaning x,
                       ExpressionMeaning y, ExpressionMeaning &all, bool &any,
                       bool &deleted,
                       Optional<OwnedArray<SemanticIndex> &> statements,
                       QualifiedType category, bool &constant);
    AnalysisResult three_way_step(TokenIndex at, ExpressionMeaning x,
                                  ExpressionMeaning y, bool &deleted,
                                  OwnedArray<SemanticIndex> &statements,
                                  QualifiedType category, bool &constant);
    AnalysisResult defaulted_three_way_end(
        TokenIndex at, const OwnedArray<uint32_t> &parameters, bool of_class,
        QualifiedType category, OwnedArray<SemanticIndex> &statements,
        bool constant, bool equality_compatible, SemanticIndex &block);
    int comparison_category(QualifiedType t);
    bool comparison_category_name(QualifiedType t, const char *name);
    bool declares_three_way(QualifiedType t);
    Optional<QualifiedType> strong_ordering_beside(QualifiedType category);
    AnalysisResult category_value(TokenIndex at, QualifiedType category,
                                  QualifiedType source, const char *name,
                                  SemanticIndex &out);
    AnalysisResult synthesized_three_way(TokenIndex at, ExpressionMeaning x,
                                         ExpressionMeaning y,
                                         QualifiedType category,
                                         ExpressionMeaning &out);
    /* whether the && chain of comparisons node calls a function that is not
       constexpr ([dcl.fct.def.default]/3's constexpr-compatible) */
    bool calls_non_constexpr(SemanticIndex node) const;
    bool may_throw_comparison(SemanticIndex node) const;
    /* [dcl.fct.def.coroutine] (declaration/coroutine-definition.cpp) */
    Optional<sema::Class> class_of_operand(QualifiedType t);
    AnalysisResult coroutine_member_call(SyntaxRef n, TokenIndex at,
                                         const ExpressionMeaning &object,
                                         const char *name,
                                         OwnedArray<ExpressionMeaning> &early,
                                         bool &found, ExpressionMeaning &m);
    AnalysisResult required_member_call(SyntaxRef n, TokenIndex at,
                                        const ExpressionMeaning &object,
                                        const char *name,
                                        OwnedArray<ExpressionMeaning> &early,
                                        const char *rule, const char *subclause,
                                        ExpressionMeaning &m);
    AnalysisResult coroutine_start(SyntaxRef n, TokenIndex at);
    AnalysisResult coroutine_finish(SyntaxRef definition);
    bool module_keyword_seen();
    bool module_keyword_scanned = false, module_interface_found = false;
    /* where the interface unit's module-declaration is, and the private
       module fragment's (module_private_found) */
    TokenIndex module_interface_at, module_private_at;
    bool module_private_found = false;
    /* an export-declaration's declarations are analysed */
    bool exporting = false;
    AnalysisResult export_declaration(SyntaxRef d);
    AnalysisResult promise_static_call(SyntaxRef n, sema::Class c,
                                       uint32_t name,
                                       OwnedArray<ExpressionMeaning> &arguments,
                                       bool quiet, bool &found, bool &ok,
                                       SemanticIndex &made);
    bool nothrow_allocation_declared();
    AnalysisResult
    coroutine_allocation(SyntaxRef n, TokenIndex at, sema::Class c,
                         const OwnedArray<ExpressionMeaning> &parameters,
                         bool on_failure);
    AnalysisResult promise_object(TokenIndex at, ExpressionMeaning &m);
    AnalysisResult await_of(SyntaxRef n, TokenIndex at, ExpressionMeaning a,
                            bool transform, ExpressionMeaning &m,
                            bool final_point);
    Optional<bool> call_may_throw(SemanticIndex node) const;
    AnalysisResult await_expression(SyntaxElement e, ExpressionMeaning &m);
    AnalysisResult yield_expression(SyntaxElement e, ExpressionMeaning &m);
    AnalysisResult coroutine_return(SyntaxRef n, SemanticIndex &built);
    AnalysisResult defaulted_equality(TokenIndex at,
                                      const OwnedArray<uint32_t> &parameters,
                                      SemanticIndex &block);
    Optional<sema::Function> implicit_member_equality(sema::Class c,
                                                      sema::Function fn);
    Optional<sema::Class> defaulted_comparison_class(sema::Function f);
    AnalysisResult defaulted_comparison_signature(SyntaxRef n, sema::Function f,
                                                  sema::Class c);
    Optional<sema::Function> declare_friend_equality(sema::Class c,
                                                     SyntaxRef definition,
                                                     sema::Function f);
    void withdraw_friend_equality(sema::Class c, sema::Function f);
    AnalysisResult implicit_friend_equality(sema::Class c,
                                            FunctionDefinition definition,
                                            SyntaxElement body,
                                            sema::Function f);
    AnalysisResult friend_function_body(sema::Class c,
                                        FunctionDefinition definition,
                                        sema::Function f);
    bool friend_names(const FriendRecord &f,
                      Optional<sema::Declared> e_declared) const;
    /* friends by the entity they name (template_entity, else befriended)
       and by the identifier of a class they name by name: the friends
       that can name an entity without a scan of all of them */
    mutable RecordChains friends_by_entity, friends_by_name,
        friends_by_granting;
    /* whether a friend declaration that names e (friend_names) has
       test(granting class) true */
    template <typename Test> bool friend_naming(EntityIndex e, Test test) const
    {
        friends_by_entity.update(friends, [](const FriendRecord &f) {
            if (f.template_entity)
                return index_of(f.template_entity);
            return index_of(f.befriended);
        });
        friends_by_name.update(friends,
                               [](const FriendRecord &f) { return f.name; });
        EntityIndex keys[2] = {e, 0};
        uint32_t i = entity_table[e].instantiation.number();
        if (i)
            keys[1] = index_of(instantiations[InstantiationRef::from_number(i)]
                                   .template_entity);
        for (EntityIndex k : keys)
            if (k)
                for (uint32_t r = friends_by_entity.first(k); r;
                     r = friends_by_entity.after(r))
                    if (friend_names(friends[r - 1], declared_or_none(e)) &&
                        test(friends[r - 1].granting))
                        return true;
        const Entity &x = entity_table[e];
        if (x.kind == Entity::Kind::ClassType)
            for (uint32_t r = friends_by_name.first(x.name); r;
                 r = friends_by_name.after(r))
                if (friend_names(friends[r - 1], declared_or_none(e)) &&
                    test(friends[r - 1].granting))
                    return true;
        return false;
    }
    bool grants(sema::Class k, sema::Declared e) const;
    bool in_friend_of(sema::Class k) const;
    bool friend_of_using_class(sema::Class naming, sema::Class declared,
                               uint32_t name) const;
    /* a function of block_declared whose name and parameter-type-list
       are these, in namespace scope, 0 if none */
    Optional<sema::Function> declared_unbound(sema::Scope scope, uint32_t name,
                                              QualifiedType type) const;
    /* [basic.scope.hiding]/2: the class or enumeration of the scope that
       the variable or function declare() declares now hides, 0 if none */
    Optional<sema::Declared> declaration_hides;
    /* [basic.scope.pdecl]/1: "The point of declaration for a name is
       immediately after its complete declarator": the declarator (an
       array's bound) may have used the name for an entity of an enclosing
       scope, which the name no longer denotes where claims about the
       declaration's expressions are placed: those are not made */
    void no_claims_after_hiding(uint32_t name);
    /* [dcl.array]/8: the type a namespace's array variable has in a block
       whose declaration of it gives or omits the major bound */
    struct BlockType {
        sema::Scope scope;
        sema::Variable entity;
        QualifiedType type;
    };
    OwnedArray<BlockType> block_types;
    AnalysisResult block_array_type(TokenIndex id, sema::Scope block,
                                    sema::Variable variable,
                                    QualifiedType type);
    QualifiedType block_type_of(sema::Variable variable) const;
    /* [basic.scope.pdecl]/7.1: the elaborated-type-specifier that is all
       of the declaration analysed now (class-key identifier ;), 0 if
       none */
    SyntaxRef sole_elaborated = 0;
    /* [basic.scope.pdecl]/7: the class an elaborated-type-specifier
       declares in scope, hidden by a non-type of the name if there is
       one */
    sema::Class declare_class(sema::Scope scope, uint32_t name, bool is_union,
                              TokenIndex class_key = TokenIndex());
    /* [dcl.meaning]/1: the declarator-id analysed now is a qualified-id
       that nominates a namespace: the scope whose member declare()
       declares again */
    bool qualified_declarator = false;
    /* the declarator being declared has dllimport (gnu_dllimport): the
       decl-specifiers' flag is in specified::gnu_flags */
    GnuFlags declarator_flags;
    /* the declarator being declared has require_constant_initialization
       (gnu_require_constant_initialization) */
    bool declarator_constinit = false;
    /* the declarator being declared is constexpr or constinit */
    bool declarator_constant = false;
    Optional<sema::Scope> qualified_scope;
    /* whether the type is, or is made of, a class or enumeration whose
       name has no external linkage; with arguments, a class template
       specialization of the weakest linkage of its template arguments
       (clang's, of a function specialization's) */

    /* [basic.link]/4.3: whether t is (an array of) an unnamed class
       without a typedef name for linkage purposes */
    bool unnamed_class_object(QualifiedType t) const;
    /* [namespace.udir]: the using-directives, each in the scope (a
       namespace or a block) it appears in; an unnamed namespace's implied
       one ([namespace.unnamed]/1) and an inline namespace's
       ([namespace.def]/7) are among them */
    struct UsingDirectiveRecord {
        sema::Scope scope;
        sema::Scope nominated;
        TokenIndex at = 0;
    };
    OwnedArray<UsingDirectiveRecord> using_directives;
    /* where a using-declaration made a class or typedef name visible in a
       scope: a lookup before it (a template's definition, analysed late)
       does not see it ([basic.scope.pdecl]) */
    struct UsingTypeSite {
        sema::Scope scope;
        uint32_t name = 0;
        TokenIndex at = 0;
    };
    OwnedArray<UsingTypeSite> using_type_sites;
    /* ... by their scope */
    mutable RecordChains using_directives_by_scope;
    /* lookup_unqualified's namespaces made visible by the directives of a
       scope and those they nominate (nominated, appears_in pairs in
       directive_closure_pool), when that scope is the first with
       directives: by scope, lookup horizon and number of directives */
    struct DirectiveClosure {
        sema::Scope scope;
        TokenIndex horizon;
        uint32_t directives = 0;
        uint32_t first = 0, count = 0;
    };
    mutable DirectiveClosure directive_closures[64];
    mutable OwnedArray<sema::Scope> directive_closure_pool;
    /* [basic.scope.namespace]/1, [namespace.def] */
    AnalysisResult namespace_definition(SyntaxRef n);
    /* [namespace.udir], [namespace.alias], [namespace.udecl] */
    AnalysisResult using_directive(UsingDirective n);
    AnalysisResult namespace_alias_definition(NamespaceAliasDefinition n);
    AnalysisResult using_declaration(UsingDeclaration n);
    /* [enum.udecl]/2: the enumerators of a scoped enumeration as if
       declared in the current scope by using-declarations */
    AnalysisResult using_enum_declaration(UsingEnumDeclaration n,
                                          sema::Scope scope);
    AnalysisResult using_declarator(UsingDeclarator n, bool if_exists = false);
    AnalysisResult using_typename(UsingDeclarator n, bool if_exists = false);
    AnalysisResult using_conversion(UsingDeclarator n, SyntaxRef id);
    /* [temp.variadic]/5: in a using-declaration the pattern is a
       using-declarator: one followed by an ellipsis, once for each element
       of the packs it names */
    AnalysisResult using_declarator_pack(UsingDeclarator n, bool if_exists);
    /* [namespace.udecl]/1, /15: the functions of e (a base class's) join
       the chain of name in class c, which `head` (the name's binding in c)
       begins and which already has functions of another base: the class's
       chain links copies of them (entity::using_shadow_of) */
    /* [namespace.udecl]/1, [enum.udecl]/2: the enumerator e introduced into
       scope as by a using-declaration (n: the declaration, at: its token) */
    /* [namespace.udecl]/19: the access of what a using-declaration introduces
       into scope: that of the declaration in a class, else none to give */
    Access introduced_access(sema::Scope scope) const;
    AnalysisResult introduce_using(SyntaxRef n, sema::Scope scope,
                                   sema::Enumerator e, TokenIndex at);
    /* [namespace.udecl]/9: the using-declaration at `at` is not one of the
       class scope's own that already names the same thing: an enumerator
       (by a using-declarator) or an enumeration (by a using-enum-declaration,
       whose enumerators it introduces) */
    AnalysisResult using_declared_once(sema::Scope scope, sema::Declared target,
                                       TokenIndex at);
    /* [namespace.udecl]/1: the enumerator e a using-declarator at t names,
       introduced into the declaration's scope */
    AnalysisResult using_enumerator(UsingDeclarator n, TokenIndex t,
                                    sema::Enumerator e);
    /* what a using-declarator that names an enumerator comes to, by what its
       nested-name-specifier nominates, the edition and whether a class is
       being defined ([namespace.udecl]/3, /8, [enum.udecl], P1099R5) */
    enum class EnumeratorUse : uint8_t {
        /* the rules of every other member decide */
        Generic,
        /* introduced into the scope of the declaration */
        Introduce,
        /* the same, with clang's warning that it is a C++20 extension */
        IntroduceAsExtension,
        /* ill-formed: a class member's name at namespace or block scope */
        ClassMemberOutsideClass,
    };
    EnumeratorUse enumerator_use(sema::Scope nominated);
    AnalysisResult using_join_chains(UsingDeclarator n, TokenIndex t,
                                     sema::Scope c, uint32_t name,
                                     sema::Function head, sema::Function e);
    /* [basic.lookup.udir]: the namespace a namespace-name, after a
       nested-name-specifier (0: none), names */
    AnalysisResult named_namespace(SyntaxRef at, SyntaxRef qualifier,
                                   TokenIndex name, sema::Namespace &n);
    /* the declarations of a declaration-seq in braces, each analysed as a
       declaration of the translation unit (its own record in
       declarations) */
    void declaration_seq_in(SyntaxRef container);
    /* [ext:gnu_pragmas] #pragma weak and redefine_extname: the first
       `count` of the unit applied to what is declared by now */
    void apply_symbol_pragmas(size_t count);
    /* ... false: its declaration is still to come */
    bool apply_symbol_pragma(const SymbolPragma &pragma);
    /* the pragmas that waited for a declaration of e's name */
    void apply_waiting_symbol_pragmas(sema::Declared e);
    void apply_weak_pragma(const SymbolPragma &pragma, sema::Declared e);
    void apply_extname_pragma(const SymbolPragma &pragma, sema::Declared e);
    size_t symbol_pragmas_read = 0;
    WaitingSymbolPragmas symbol_pragmas_waiting;
    /* the entities made before this one were asked about */
    uint32_t symbol_pragma_entities = 0;
    /* [basic.lookup.qual]: the scope a nested-name-specifier nominates: a
       namespace (global: the global namespace, entity 0), a class or an
       enumeration */
    struct NominatedScope {
        sema::Scope entity;
        bool global = false;
        /* [temp.dep.type]/9: the nested-name-specifier names a dependent
           type (only when the caller allows one; entity is then 0) */
        TypeIndex dependent = 0;
        /* [expr.prim.id.qual]/1, [basic.lookup.qual]/6: the type of a last
           template-id naming a non-class type (an alias template's), only
           with scalar_qualifier_allowed (a pseudo-destructor's) */
        TypeIndex scalar;
    };
    bool scalar_qualifier_allowed = false;
    Analysed<NominatedScope>
    nested_name_specifier(NestedNameSpecifier n, bool dependent_allowed = false,
                          bool member_pointer = false,
                          Optional<sema::Scope> object_class = {});
    /* whether class c's scope, for unqualified lookup of name, is to be
       passed over: found only in a dependent base ([temp.dep]/3); unknown
       when a dependent base and another one both may have it */
    /* [temp.dep.type]/9: whether a base-specifier's class-or-decltype in
       class template specialization c's class-specifier names one of the
       template-parameters (bound in c) */
    bool dependent_base_specifier(sema::Class c, SyntaxElement name) const;
    bool member_class_dependent_base(sema::Class c, SyntaxElement name) const;
    uint32_t own_pack_parameter(uint32_t name) const;
    uint32_t explicit_argument_position(TemplateRef ft, uint32_t i);
    bool defined_by_class_pattern(sema::Declared e) const;
    /* [temp.variadic]/5: whether parameter k of ft is a pack whose type
       expands an enclosing specialization's pack, of size arguments */
    bool expanded_pack_size(TemplateRef ft, uint32_t k, uint32_t &size);
    /* the explicit arguments of each such pack made one pack argument, so
       that argument i is parameter i's */
    struct TemplateArgument;
    void group_expanded_packs(TemplateRef ft,
                              OwnedArray<TemplateArgument> &arguments);
    AnalysisResult base_class_name(SyntaxElement name, SyntaxRef n,
                                   Optional<sema::Declared> &base,
                                   TokenIndex &id);
    bool in_dependent_base_only(sema::Class c, uint32_t name,
                                bool &unknown) const;
    /* [temp.res]/3: typename-specifier, as a type */
    AnalysisResult typename_type(SyntaxRef n, TypeIndex &type, Qualifiers &cv);
    AnalysisResult missing_member(TokenIndex t, sema::Scope scope);
    /* a dependent type of kind, one per name and value in list */
    TypeIndex dependent_type(OwnedArray<sema::Declared> &list,
                             RecordChains &by_operand, Entity::Kind kind,
                             uint32_t name, uint64_t value);
    /* the type typename Q::name for a dependent Q, one per Q and name */
    TypeIndex dependent_member_type(TypeIndex qualifier, uint32_t name);
    bool names_dependent_entity(TokenIndex first, TokenIndex end) const;
    bool names_template_argument(SyntaxElement a, unsigned depth = 0) const;
    SyntaxElement parameter_declared(SyntaxElement within, uint32_t name) const;
    bool names_keyword(TokenIndex first, TokenIndex end,
                       StandardKeyword keyword) const;
    bool specifiers_name_argument(SyntaxElement written, unsigned depth) const;
    bool pack_depends(sema::Declared pack_declared) const;
    OwnedArray<sema::Declared> dependent_members;
    RecordChains dependent_members_by_operand;
    OwnedArray<sema::Declared> dependent_written_types;
    RecordChains written_types_by_key;
    /* the names of a dependent_written type's tokens that an alias
       template's instantiation bound to a dependent type, with the
       type (element UINT32_MAX), or to the elements of a pack (one
       entry each, in order): entity first_member, member_count of them;
       [abi:mangle.expression] mangles those names as the types */
  public:
    struct WrittenBinding {
        uint32_t identifier = 0;
        uint32_t element = UINT32_MAX;
        QualifiedType type;
        /* a cast-expression's type-id analysed there (identifier 0): the
           cast's syntax node */
        uint32_t cast = 0;
        /* a name bound to a pack: the position plus one of the alias
           template's parameter it is (sizeof...(P) mangles it); 0 else */
        uint32_t pack_position = 0;
        /* a callee template-id with no arguments of its own call, f<A>():
           the specialization it names (cast: the template-id's node); of a
           name bound to a pointer or reference parameter (identifier), the
           object or function its argument names.  Of a name bound to a
           pack of values (a class template's index pack) the element's
           enumerator, or the empty pack itself; of a call none of whose
           operands depends (cast: the call's node, element: of the
           enclosing expansion) the specialization called */
        EntityIndex specialization = 0;
        /* a functional cast of a placeholder for a deduced class type,
           C(e...): the class template (cast: the postfix-expression's
           node), which cv <type> names alone */
        Optional<sema::Declared> placeholder;
    };
    OwnedArray<WrittenBinding> written_bindings;
    bool builtin_template_value(SyntaxRef whole, SyntaxElement n,
                                uint32_t element, WrittenBinding &part) const;
    /* the class template (an alias template too, with alias) that x, a
       name or N::name, names alone; 0 for any other */
    Optional<sema::Declared> placeholder_template_named(SyntaxElement x,
                                                        bool alias = false);
    OwnedArray<EnableIfTerm> enable_if_terms;
    OwnedArray<EnableIfCondition> enable_if_chains;
    /* (also: bindings of the caller's, which tell the type apart too) */
    TypeIndex dependent_written_type(
        SyntaxRef n, bool every_name = false,
        Optional<const OwnedArray<WrittenBinding> &> also = {});
    /* the tags of an expression's structure (expression_structure): a
       node (word its syntax_kind, a its first tag_children: a the child,
       b the next), a token (word its kind << 48, keyword << 24 and
       op_or_punc), a non-type template parameter (word its position), an
       entity or identifier (a), a literal (tag_literal plus its
       literal_kind: word its value, a its fundamental_type).  Plain: a tag
       is a number, tag_literal + literal_kind, kept in a uint32_t field */
    enum StructureTag : uint32_t {
        TagNone = 1,
        TagToken = 2,
        TagParameter = 3,
        TagEntity = 4,
        TagIdentifier = 5,
        TagFloating = 6,
        TagNode = 7,
        TagChildren = 8,
        /* sizeof ( T ) and alignof ( T ), T a type template-parameter:
           word its position */
        TagSizeofParameter = 9,
        TagAlignofParameter = 10,
        /* a type template-parameter's name (T in T::v): word its position
           ([temp.over.link]/6: the names do not matter) */
        TagTypeParameter = 11,
        /* a pointer or reference type, or a cv-qualified type parameter:
           word its kind << 8 and cv, a the type it is made of */
        TagDerivedType = 12,
        TagLiteral = 16,
    };
    /* the parts of structure s: its tag, word, a and b */
    void expression_structure_parts(uint32_t s, uint32_t &tag, uint64_t &word,
                                    uint32_t &a, uint32_t &b) const
    {
        tag = expression_nodes[s].tag;
        word = expression_nodes[s].word;
        a = expression_nodes[s].a;
        b = expression_nodes[s].b;
    }

  private:
    /* (every_name: each name of a type, not only those of a dependent
       one: a value kept as written, dependent_value_entity) */
    void collect_written_bindings(SyntaxRef n,
                                  OwnedArray<WrittenBinding> &found,
                                  bool every_name = false);
    bool names_nothing_dependent(SyntaxRef x);
    void stand_in_packs(SyntaxRef n, OwnedArray<sema::Pack> &packs,
                        OwnedArray<Entity> &saved);
    void restore_packs(OwnedArray<sema::Pack> &packs,
                       OwnedArray<Entity> &saved);
    void collect_written_casts(SyntaxElement x,
                               OwnedArray<WrittenBinding> &found);
    bool ends_in_ellipsis(SyntaxElement a) const;
    bool value_pack(sema::Declared pack_declared) const;

  public:
    /* an enclosing template's parameter in a constraint's type
       (constraint_type): the stand-in for it, apart from the member
       template's own parameter of the same position */
    struct OuterParameter {
        EntityIndex parameter = 0;
        Optional<sema::Declared> stand_in;
        TypeIndex type = 0;
    };
    OwnedArray<OuterParameter> outer_parameters;
    bool outer_parameter_clashes(sema::TemplateName t, sema::Scope outer) const;

  private:
    void collect_written_calls(SyntaxElement x, uint32_t element,
                               OwnedArray<WrittenBinding> &found);
    bool collect_written_expansion(SyntaxElement a,
                                   OwnedArray<WrittenBinding> &found);
    /* a block scope in the current one, made current */
    sema::Scope open_scope(Optional<sema::Declared> conflicts_declared,
                           bool parameters);
    AnalysisResult pointer_operator(SyntaxRef op, QualifiedType &type,
                                    DeclaratorMeaning &m);
    /* [ext:clang_vla] the declarator being analysed is a block-scope
       variable's, whose array bounds may be run-time values (cleared
       while its function parameters and bound expressions are analysed) */
    bool variable_length_declarator = false;
    /* ... and has an initializer, which needs a bound clang folds to be
       constant */
    bool initialized_declarator = false;
    /* a simple-declaration's declarator whose array bounds clang requires
       to be constant (an error, not an extension, when one is not) */
    bool constant_bound_declarator = false;
    /* [ext:clang_vla] the next type-id's array bounds may be run-time
       values in a function body (a cast's, sizeof's, typeof's, a block
       alias's; type_id clears it) */
    bool variable_type_id = false;
    /* [ext:clang_matrix_type] the subscript operand about to be analysed is
       the first subscript of a matrix element m[i][j] */
    bool matrix_row_allowed = false;
    /* [ext:clang_vla] the next type-id is a type trait's argument, whose
       array bounds may be run-time values anywhere (type_id clears it) */
    bool variable_trait_type_id = false;
    /* a placeholder type's deduction ([dcl.type.auto.deduct]) is running */
    bool placeholder_deduction = false;
    /* matching a partial specialization met a trailing pack-expansion pattern
       that is no pack's name: a non-deduced context */
    bool matched_nondeduced_pattern = false;
    bool depends_on_run_time_state(SemanticIndex n) const;
    /* the checks of a declaration whose type has a variable length array
       in it (declarator-meaning.cpp) */
    AnalysisResult variable_length_declaration(SyntaxRef declaration,
                                               QualifiedType type,
                                               bool permitted, bool initialized,
                                               bool typedef_);
    AnalysisResult array(SyntaxRef at, SyntaxElement bound,
                         QualifiedType &type);
    AnalysisResult reference(SyntaxRef at, bool rvalue, QualifiedType &type,
                             DeclaratorMeaning &m);
    /* [dcl.ref]/6: the type lvalue (rvalue) reference to type, a reference
       type collapsing; type is not cv void */
    QualifiedType reference_to(QualifiedType type, bool rvalue);
    /* the array type array (a record of type::Kind::Array) is with its
       element type replaced by element (its bound kept) */
    TypeIndex array_with_element(const struct Type &array,
                                 QualifiedType element);
    /* [dcl.fct] */
    AnalysisResult function(SyntaxRef parameters, QualifiedType &type);
    AnalysisResult
    misplaced_function_qualifiers(SyntaxRef n, QualifiedType type, bool member);
    AnalysisResult gnu_attribute_specifier(SyntaxRef n, GnuAttributeSet &g);
    /* ... of each of those before a declaration (leading_gnu_attributes) */
    AnalysisResult leading_gnu_attribute_set(SyntaxRef declaration,
                                             GnuAttributeSet &g);
    /* a declarator's attributes with its declaration's, whose section,
       abi_tag and the like give way */
    void join_gnu_attributes(GnuAttributeSet &declarator,
                             const GnuAttributeSet &declaration);
    /* what of g describes the entity e, of the flags those in kept */
    void set_gnu_attributes(sema::FunctionOrVariable e,
                            const GnuAttributeSet &g, GnuFlags kept);
    /* a declaration that takes no attributes of the symbol or its layout
       (a friend, a special member, a lambda): one among flags, or a
       section, is refused rather than left out */
    AnalysisResult refuse_unapplied_attributes(SyntaxRef at,
                                               const GnuAttributeSet &g);
    /* the same for the GNU attributes before a declaration */
    AnalysisResult refuse_unapplied_leading_attributes(SyntaxRef declaration);
    /* [impl.clang] enable_if's condition kept for the symbol: appended to
       chain, which is returned (ext/gnu/attribute.cpp) */
    AnalysisResult enable_if_condition_added(SyntaxElement condition,
                                             uint32_t &chain);
    /* boolean: e is converted to bool */
    AnalysisResult enable_if_condition_terms(SyntaxElement e, bool boolean);
    /* the conditions of first, then those of second */
    uint32_t enable_if_joined(uint32_t first, uint32_t second);
    AnalysisResult add_gnu_abi_tag(SyntaxRef at, TokenIndex literal,
                                   GnuAttributeSet &g);
    AnalysisResult gnu_integer_argument(SyntaxRef at, SyntaxElement argument,
                                        uint64_t &value);
    AnalysisResult gnu_cleanup_function(SyntaxRef at, SyntaxElement a,
                                        uint32_t count, GnuAttributeSet &g);
    bool gnu_cleanup_takes_pointer(sema::Function function) const;
    bool code_align_argument(TokenIndex at) const;
    AnalysisResult assume_argument(Statement n, SyntaxElement c, TokenIndex &t,
                                   SemanticIndex &condition);
    StatementAttribute statement_attribute_at(TokenIndex t) const;
    bool fallthrough_statement(SyntaxElement s) const;
    bool case_or_default_label(SyntaxElement s) const;
    AnalysisResult gnu_attribute_specifier(SyntaxRef n, Specified &s);
    /* [expr.const]: why an evaluation could not tell, when a function it
       calls was refused (its reason), else the evaluation's own; cleared
       when read */
    const char *evaluation_cause = "";
    /* ... and, when that function's body was not analysed, its refusal
       (body_failures' index plus one), which the report names */
    uint32_t evaluation_failed_body = 0;
    const char *expr_const_reason()
    {
        const char *r = "expr.const";
        if (evaluation_cause[0])
            r = evaluation_cause;
        evaluation_cause = "";
        return r;
    }
    void record_target_features(SyntaxRef definition, sema::Function f,
                                TokenIndex body);
    TokenIndex non_literal_variable(SemanticIndex block);
    AnalysisResult defer_unsupported_body(SyntaxRef n, sema::Function f,
                                          size_t before, AnalysisResult r);
    AnalysisResult gnu_compound_literal(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult gnu_vector_type(SyntaxRef at, uint64_t bytes,
                                   QualifiedType &type);
    AnalysisResult gnu_mode_type(SyntaxRef at, TokenIndex mode,
                                 QualifiedType &type);
    AnalysisResult array_element_alignment(SyntaxRef at, QualifiedType declared,
                                           QualifiedType element,
                                           uint32_t through);
    uint32_t leading_gnu_attributes(SyntaxRef n) const;
    /* a variable's declaration whose one declarator has a
       brace-or-equal-initializer */
    static bool declares_initializer(SyntaxRef declaration);
    bool same_abi_tag(TokenIndex a, TokenIndex b) const;
    bool class_specifier_before(SyntaxRef seq, uint32_t i) const;
    bool gnu_or_without_effect(SyntaxRef n) const;
    bool destroying_delete_tag(QualifiedType t) const;
    TokenIndex statement_only_attribute(TokenIndex first, TokenIndex end) const;
    bool standard_attribute_token(TokenIndex t, TokenIndex first,
                                  const char *name) const;
    /* [dcl.attr.grammar]: every attribute at n (an attribute-specifier,
       -seq or -list) changes nothing vcc generates */
    bool attributes_without_effect(SyntaxElement n) const;
    /* ... or [[noreturn]], whose GCC flag goes into flags */
    bool attributes_as_gnu(SyntaxElement n, GnuFlags &flags) const;
    bool gnu_attributes_without_effect(SyntaxElement n) const;
    bool attribute_arguments_are_messages(SyntaxElement c) const;
    bool class_head_attributes_without_effect(SyntaxElement c) const;
    bool alignment_attribute_seq(SyntaxElement c) const;
    /* the attributes of an attribute-specifier-seq, alignment-specifier
       or GNU attribute specifier c, each with its rule */
    void attribute_uses(SyntaxElement c, OwnedArray<AttributeUse> &out) const;
    /* [dcl.attr.grammar]/5: each attribute of c may appertain to subject
       (ill-formed if not, under the rule's subclause) and analysis knows
       it (unsupported if not); the GNU flags they record go into flags */
    AnalysisResult attributes_appertain(SyntaxElement c,
                                        AttributeSubject subject,
                                        GnuFlags &flags);
    /* [dcl.enum]/1: the attributes c of an enum-head, which nothing
       generated depends on (a layout or symbol attribute is refused) */
    AnalysisResult enum_head_attributes(SyntaxElement c, EnumPacking &packing);
    /* whether a visibility attribute (not type_visibility) is among c's
       tokens: a class's, which -fvisibility= gives way to */
    bool has_visibility_attribute(SyntaxElement c) const;
    uint32_t attributes_without_effect_before(SyntaxRef declaration) const;
    bool pack_only_expanded(uint32_t name, TokenIndex first,
                            TokenIndex end) const;
    bool declares_unnamed_class(SyntaxRef seq) const;
    /* [ext:gnu_library_builtins] the function __builtin_NAME (an
       identifier) declares at its first use, 0 if it is not one */
    Optional<sema::Declared> library_builtin(uint32_t name);
    Optional<sema::Declared> allocation_builtin(uint32_t name);
    /* whether f is a usual global allocation (or deallocation) function,
       one __builtin_operator_new (or _delete) may call */
    bool usual_global_allocation(sema::Function f, bool deallocation);
    bool named_in_std(TypeIndex t, Entity::Kind kind, const char *name) const;
    bool builtin_letter_type(char letter, QualifiedType &t);
    bool builtin_signature_next(const char *&s, QualifiedType &t);
    Optional<sema::Declared>
    compiler_builtin(uint32_t name, const char *spelling, size_t length);
    sema::Function declare_builtin(uint32_t name, uint32_t symbol,
                                   QualifiedType result,
                                   CheckedSpan<const QualifiedType> parameters,
                                   bool variadic, GnuFlags flags,
                                   bool non_throwing = false);
    QualifiedType builtin_pointer(FundamentalType f, Qualifiers pointee_cv);
    QualifiedType builtin_scalar(FundamentalType f);
    bool library_type(const char *&p, QualifiedType &t);
    Optional<sema::Declared> library_function_builtin(uint32_t name,
                                                      const char *spelling,
                                                      size_t length);
    /* the parameters of the function declarator analysed last: a function
       definition's, with the types they have in its body ([dcl.fct]/5's
       adjustment, top-level cv-qualifiers kept) */
    struct ParameterMeaning {
        TokenIndex id = 0;
        QualifiedType type;
        /* its parameter-declaration, and the initializer-clause of its
           default argument ([dcl.fct.default]/1), none if it has none */
        SyntaxRef declaration = 0;
        SyntaxElement default_argument;
        /* [temp.variadic]/5: an element of the function parameter pack
           (an instantiation's) of this name, id 0 */
        uint32_t pack_name = 0;
        /* in an instantiation: its declaration named a template argument
           (argument_named) */
        bool argument_dependent = false;
    };
    /* [dcl.fct.default]/4: a function template's default arguments, which
       any of its declarations may give; its specializations are made from
       one declarator (function_templates' index plus one) */
    struct TemplateDefaultArgument {
        uint32_t template_index = 0, parameter = 0;
        SyntaxElement argument;
    };
    OwnedArray<TemplateDefaultArgument> template_default_arguments;
    /* function_parameters' default arguments kept as the template's, and
       how many parameters of the template have one then */
    uint32_t hold_template_defaults(uint32_t template_index);
    /* [dcl.fct.default]: the default arguments of function_parameters,
       which the declaration n of the function f gives it (specialization:
       f a function template's specialization, its template's) */
    uint32_t trailing_default_arguments(
        const OwnedArray<ParameterMeaning> &parameters) const;
    AnalysisResult default_arguments(SyntaxRef n, sema::Declared f_declared,
                                     Entity::Kind kind,
                                     bool specialization = false);
    /* the member functions of the classes being defined whose default
       arguments wait for the class to be complete ([class.mem]/6): their
       parameters are member_default_parameters[first .. first + count) */
    struct PendingDefaultArguments {
        sema::Function function;
        SyntaxRef declaration = 0;
        uint32_t first = 0, count = 0;
        /* (defer_default_arguments: a friend's) */
        Optional<sema::Class> complete_class;
        /* a drain is analysing or has analysed it */
        bool claimed = false;
    };
    OwnedArray<PendingDefaultArguments> pending_defaults;
    OwnedArray<ParameterMeaning> member_default_parameters;
    /* ... analysed now, of the complete class c */
    bool analysing_member_defaults = false;
    unsigned default_drains = 0;
    /* the function whose default argument is analysed: a lambda in it
       belongs to the function ([abi:closure-types]) */
    Optional<sema::Function> default_argument_function;
    /* the entities made before the default argument was analysed are
       below this */
    EntityMark default_argument_entities_from{0};
    Optional<sema::Scope> default_argument_param_scope;
    /* the scope an expression is in, a default argument's that of its
       function's declaration */
    sema::Scope expression_context() const
    {
        if (default_argument_param_scope &&
            current_scope == default_argument_param_scope)
            return current_scope.parent();
        return current_scope;
    }
    /* an init-capture's initializer in a default argument is analysed */
    bool init_capture_in_default = false;
    bool evaluated_in_default();
    AnalysisResult member_default_arguments(sema::Class c);
    /* [dcl.fct.default]/4: "a function declaration in block scope has its
       own set of default arguments": a function declared in the block
       block_defaults_scope has its set emptied for that block (what the
       declarations of the block add is the set), and the set it had is
       put back where the block ends (block_defaults_restore) */
    Optional<sema::Scope> block_defaults_scope;
    struct BlockDefaultSave {
        sema::Scope scope;
        sema::Function function;
        uint32_t first = 0, count = 0;
        bool unknown = false;
    };
    OwnedArray<BlockDefaultSave> block_default_saves;
    /* [namespace.udecl]/16: constructors inherited before their base
       constructor's default arguments were analysed (a member of a class
       still being defined): each copies the defaults once they are */
    struct InheritedDefaults {
        Optional<sema::Declared> inherited;
        EntityIndex base;
    };
    OwnedArray<InheritedDefaults> inherited_defaults;
    void block_defaults_open(sema::Function f);
    void block_defaults_restore(sema::Scope scope);
    /* ... of the member function f declared by declaration: kept for then */
    /* complete_class: the class whose } the arguments wait for, where it
       is not f's own (a friend function) */
    void defer_default_arguments(sema::Function f, SyntaxRef declaration,
                                 const OwnedArray<ParameterMeaning> &list,
                                 Optional<sema::Class> complete_class = {});
    /* the default arguments' initializations: a function's are
       [entity::first_default .. + its parameter count), 0 for a parameter
       without one */
    OwnedArray<SemanticIndex> default_argument_nodes;
    /* [dcl.fct.default]/4: the other namespace whose declarations gave a
       function its present set */
    struct DefaultArgumentScope {
        sema::Function function;
        sema::Scope scope;
    };
    OwnedArray<DefaultArgumentScope> default_argument_scopes;
    /* in typeid's first analysis of an operand, which only asks its type:
       a typeid inside is not analysed twice (it would double per level) */
    bool typeid_probing = false;
    /* [basic.def.odr]/8, [temp.inst]/4: the functions a default argument
       names (its constructors, destructors, functions called) are needed
       by a call that uses it, not by the declaration, which analyses it
       unevaluated: kept per argument's node (a range of
       default_argument_needed), marked needed by default_argument_used */
    struct DefaultArgumentNeedRange {
        SemanticIndex node;
        uint32_t first = 0, count = 0;
    };
    OwnedArray<DefaultArgumentNeedRange> default_argument_need_ranges;
    OwnedArray<sema::Function> default_argument_needed;
    /* the unevaluated depth of the default argument analysed (0: none) */
    unsigned default_argument_unevaluated = 0;
    /* the lambda-expressions the call that uses it is in (a default argument
       instantiated at the call): not in the default argument */
    size_t default_argument_lambdas = 0;
    /* ... and the substitution depth there: a template's declaration
       substituted inside the argument (a constructor's constraints in its
       overload resolution) uses nothing the argument does */
    unsigned default_argument_substituting = 0;
    void default_argument_used(SemanticIndex node);
    OwnedArray<ParameterMeaning> function_parameters;
    /* [temp.variadic]/2: the name of the function parameter pack of no
       parameters function_parameters has, 0 if none */
    uint32_t function_empty_pack = 0;
    /* the cv-qualifier-seq of the function declarator analysed last
       ([dcl.fct]/6: only a member function's) and its ref-qualifier */
    Qualifiers function_cv;
    RefQualifier function_ref = RefQualifier::None;
    bool function_qualified() const
    {
        return function_cv || function_ref != RefQualifier::None;
    }
    /* ... and whether its first parameter is an explicit object parameter */
    bool function_explicit_object = false;
    /* an explicit object member function is called only through an object
       expression ([over.match.funcs]/4): the call being made as one's, of
       the entity called (explicit_object_pending: the call of member
       templates that does; call_with checks the function it calls) */
    bool explicit_object_pending = false;
    Optional<sema::Function> explicit_object_callee;
    /* ... and its exception specification ([except.spec]/1), which the
       declarator takes into its meaning (declarator_meaning::exceptions) */
    ExceptionSpecification function_exceptions;
    /* the sets of types of the dynamic exception specifications
       (exception_specification::first_type), each sorted, its types
       distinct */
    OwnedArray<uint32_t> exception_types;
    /* a declarator analysed now may have a cv-qualifier-seq: a member
       declarator, or one whose declarator-id is a qualified-id */
    bool in_member_declarator = false;
    /* the class whose constructor or destructor special_member_declarator
       analyses */
    Optional<sema::Scope> special_member_class;
    /* in a member-declaration, where clang::reinitializes is without
       effect; elsewhere clang rejects it, and vcc refuses it */
    bool in_member_declaration = false;
    bool reanalysing_member_declarator = false;
    /* in a member function template's declarator: 1 the template's own
       (member-template.cpp), 2 a specialization's (instantiation.cpp) */
    uint8_t in_member_template_declarator = 0;
    /* enters (which 1 or 2) or leaves (0) a member function template's
       declarator, a member declarator */
    void member_template_declarator(uint8_t which)
    {
        in_member_declarator = which != 0;
        in_member_template_declarator = which;
    }
    /* [dcl.fct.spec]/2: virtual is analysed on a member-declaration's
       decl-specifier-seq only; a member-declarator's virt-specifiers and
       pure-specifier ([class.mem]/1) for the declarator it holds */
    bool virtual_allowed = false;
    /* [dcl.stc]/8: mutable is analysed on a member-declaration's
       decl-specifier-seq only */
    bool mutable_allowed = false;
    /* [class.friend]: friend is analysed on a friend declaration's
       decl-specifier-seq only */
    bool friend_allowed = false;
    /* a friend function's declarator: a qualified declarator-id leaves the
       class being defined ([class.friend]/1, [basic.lookup.qual]/3) */
    bool friend_declarator = false;
    /* [ext:gnu_float128] the expression analysed next may name an object of
       type __float128 (or a copy of one through an identity cast): set by
       the contexts that only pass the value on (a function's argument, a
       cast's operand), cleared by expression(); every other use of a
       binary128 value is not analysed */
    bool binary128_value_passes = false;
    /* [ext:clang_atomic] the expression analysed next is the operand of &,
       sizeof or an assignment's left operand: an atomic object stays one
       (anywhere else it is read, expression) */
    bool atomic_object_operand = false;
    /* [ext:clang_atomic] the value type of an atomic type the operations
       are analysed for (an integer, enumeration or pointer of 1, 2, 4 or 8
       bytes, which the code generator reads and writes with one
       instruction); 0 for any other */
    TypeIndex atomic_moved_value_type(QualifiedType t) const;
    TypeIndex atomic_value_type(QualifiedType t) const;
    AnalysisResult atomic_value_check(SyntaxRef n, QualifiedType value);
    /* whether e (analysed as m, of type __float128) is an object's name or
       an identity cast of one: a value that is only passed on */
    AnalysisResult passed_expression(SyntaxElement e, ExpressionMeaning &m);
    AnalysisResult passed_target_expression(SyntaxElement e,
                                            QualifiedType target,
                                            ExpressionMeaning &m);
    /* whether a conversion of a __float128 or complex value to another
       type, or from one, is the one analysis does not handle yet */
    bool binary128_or_complex(QualifiedType t) const;
    bool binary128_conversion(QualifiedType from, QualifiedType to) const;
    /* ---- placeholder types and decltype (placeholder-type-specifier.cpp,
       decltype-specifier.cpp) ---- */
    /* [dcl.spec.auto]/4: the decl-specifier-seq analysed next may have a
       placeholder-type-specifier (a variable's or function's declaration);
       decl_specifier_seq clears it */
    bool placeholder_allowed = false;
    /* [dcl.spec.auto]/6: "A program that uses a placeholder type in a
       context not explicitly allowed in this subclause is ill-formed": the
       context the decl-specifier-seq analysed next is in, when it is one
       that never allows one (a cast's type-id, sizeof's, a template
       argument, an enum-base); decl_specifier_seq clears it */
    const char *placeholder_forbidden = "";
    bool has_trailing_return_type(SyntaxElement d) const;
    /* a declarator's declaration whose type has a placeholder (placeholder),
       or a function's: what [dcl.spec.auto] allows of it */
    AnalysisResult placeholder_declaration(SyntaxRef declaration,
                                           const DeclaratorMeaning &m,
                                           QualifiedType type,
                                           Entity::Kind kind, bool placeholder,
                                           bool initialized);
    /* [dcl.spec.auto]/13: a variable declared with a placeholder that
       redeclares an earlier variable (or defines one by a qualified name):
       its type deduced from INIT before the declaration is matched
       (placeholder cleared); false leaves both unchanged */
    AnalysisResult redeclared_placeholder_variable(SyntaxRef declaration,
                                                   const DeclaratorMeaning &m,
                                                   SyntaxElement init,
                                                   QualifiedType &type,
                                                   bool &placeholder);
    /* [over.load]/3: no function of the name has TYPE's parameters */
    bool other_function_of_placeholder(sema::Declared prior, sema::Scope scope,
                                       QualifiedType type) const;
    /* [dcl.spec.auto]/1: the placeholder type of auto or decltype(auto),
       of type-constraint C auto when named_concept is the position plus
       one of the type-constraint in placeholder_constraints */
    QualifiedType placeholder_type(bool decltype_auto,
                                   uint32_t constraint_position = 0);
    /* whether t is or contains (through pointers, references, arrays and
       a function's return type) a placeholder type, and which (concept:
       its type-constraint's concept, 0 for none) */
    /* [dcl.type.class.deduct]/1: the placeholder for a deduced class type
       that the template-name named_template is */
    QualifiedType class_placeholder_type(sema::Declared named_template);
    /* the template-name a placeholder for a deduced class type in t (t
       itself, no declarator over it) is; 0 for another type */
    Optional<sema::Declared> placeholder_class_template(QualifiedType t) const;
    /* whether deduced is a specialization of the class template that
       named_template names: the one case in which deducing as for auto
       gives what [over.match.class.deduct] does */
    bool specializes_placeholder_template(sema::Declared named_template,
                                          QualifiedType deduced);
    bool
    contains_placeholder(QualifiedType t, Optional<bool &> decltype_auto = {},
                         Optional<uint32_t &> constraint_position = {}) const;
    /* [dcl.type.decltype]/1: the type decltype ( expression ) denotes */
    AnalysisResult decltype_type(SyntaxRef n, QualifiedType &type);
    AnalysisResult clang_type_transformation(ClangTypeTransformation n,
                                             QualifiedType &type);
    OwnedArray<sema::Declared> type_transformations;
    RecordChains type_transformations_by_operand;
    /* the type decltype(E) denotes for E analysed as m, E unparenthesized
       id-expression or class member access when named; false when the
       entity it names is not known */
    bool decltype_of(const ExpressionMeaning &m, bool named,
                     QualifiedType &type);
    /* whether operand (an expression's syntax) is an unparenthesized
       id-expression or class member access */
    bool names_entity(SyntaxElement operand) const;
    /* [dcl.type.auto.deduct]: the type replacing declared (which contains a
       placeholder) for the initializer E analysed as e (named:
       names_entity of it), and what replaced the placeholder in it */
    /* [dcl.type.auto.deduct]/6: the type-constraint's immediately-declared
       constraint for u satisfied, of a placeholder whose type-constraint is
       placeholder_constraints[named_concept - 1] (0: none) */
    AnalysisResult placeholder_constraint(SyntaxRef at,
                                          uint32_t constraint_position,
                                          QualifiedType u);
    AnalysisResult deduce_placeholder(SyntaxRef at, QualifiedType declared,
                                      const ExpressionMeaning &e, bool named,
                                      QualifiedType &deduced,
                                      QualifiedType &replacement);
    /* [dcl.type.auto.deduct]/4: the invented type template parameter U
       (its typedef-name entity, made once) */
    Optional<sema::Declared> invented_parameter;
    /* t with its placeholder replaced by by */
    QualifiedType replace_placeholder(QualifiedType t, QualifiedType by);
    /* a, with the part that the placeholder of p stands for replaced by
       p's placeholder (a non-deduced context, [temp.deduct.funcaddr]/2) */
    QualifiedType placeholder_part_of(QualifiedType p, QualifiedType a);
    /* the function type f with its return type replaced by returns */
    QualifiedType function_returning(QualifiedType f, QualifiedType returns);
    /* a deduced type the analysis does not take (array, function, void) */
    AnalysisResult deduced_type_supported(SyntaxRef at, QualifiedType t);
    /* [dcl.spec.auto]/7: the type the init-declarators of the declaration
       analysed now deduced for the placeholder (none before the first);
       init_declarators and condition save and restore it */
    QualifiedType declaration_deduced;
    /* [dcl.spec.auto]/7: the declaration analysed now has a placeholder in
       its decl-specifier-seq and more than one init-declarator */
    bool placeholder_group = false;
    /* the variable whose initializer deduces its type now (saved and
       restored around the deduction) */
    Optional<sema::Variable> deducing_variable;
    Optional<sema::Variable> initializing_variable;
    /* the non-static data member whose default member initializer is
       analysed (in a constructor), 0 elsewhere */
    Optional<sema::Field> initialized_member;
    Optional<sema::Function> dmi_enclosing_function;
    /* [dcl.spec.auto]/11: a use of e, whose type may have an undeduced
       placeholder */
    AnalysisResult undeduced_use(TokenIndex t, sema::FunctionOrVariable e);
    /* the member function bodies of the class being defined that wait for
       its closing brace (defining_bodies, of defining_bodies_class) */
    Optional<OwnedArray<SyntaxRef> &> defining_bodies;
    Optional<sema::Class> defining_bodies_class;
    bool deduce_member_body_now(sema::Function e);
    /* [dcl.spec.auto]/8-9: a return statement's operand (or none) in a
       function whose declared return type has a placeholder */
    AnalysisResult deduce_return(SyntaxRef at,
                                 Optional<const ExpressionMeaning &> e,
                                 bool named);
    /* a function body's analysis begins and ends: its declared return
       type's deduction ([dcl.spec.auto]/3, /9), its return type after */
    void begin_return_deduction(QualifiedType returns);
    AnalysisResult finish_return_deduction(SyntaxRef definition,
                                           AnalysisResult result,
                                           QualifiedType &returns);
    /* [dcl.fct.spec]/3: explicit is analysed on a conversion function's
       decl-specifier-seq only */
    bool explicit_allowed = false;
    /* clang's enable_if accepted: in a constructor template's declarator
       (constructor_template_declarator) */
    bool enable_if_allowed = false;
    /* a namespace-scope function template's declarator, where a condition
       that is not constant true is left unanalysed and counted: a call that
       would choose the template is not followed */
    bool enable_if_template_allowed = false;
    uint32_t enable_ifs_unanalysed = 0;
    /* the position of the parameter whose default argument is analysed,
       counted from the last, which is 1 ([abi:closure-types]) */
    uint32_t default_argument_from_end = 0;
    /* a constructor's declarator, where a condition that is not constant
       true waits for the parameters (enable_if_deferred), and how many did
       in the declaration analysed */
    bool enable_if_deferral_allowed = false;
    uint32_t enable_ifs_deferred = 0;
    /* construct()'s caller stores a result that is no construct node
       (an immediate construction's value) */
    bool immediate_value_stored = false;
    /* in the substatement of an if consteval that is only constant
       evaluated */
    bool consteval_branch = false;
    /* [impl.clang] an array bound is analysed as a constant-evaluated
       context of its own, where a call of an immediate function is an
       immediate invocation even in an immediate function (clang's
       ConstantEvaluated expression evaluation context) */
    bool array_bound_context = false;
    /* the constant evaluator does not destroy a discarded temporary: where
       it may be asked to (a constexpr function's body) one that needs
       destruction is still refused */
    bool in_constexpr_function() const
    {
        return index_of(function_state.function) &&
               function_state.function.value().constexpr_function();
    }
    bool immediate_function_context() const
    {
        if (array_bound_context)
            return false;
        return consteval_branch ||
               (index_of(function_state.function) &&
                entity_table[index_of(function_state.function)].immediate);
    }
    /* construct() is called for a base class subobject, which may be of an
       abstract class ([class.abstract]/2) */
    bool constructing_base = false;
    /* a trait's initialization is judged "in a context unrelated to" its
       types ([meta.unary.prop]/9): no class grants it access.  What that
       initialization asks to be analysed (a template's declaration, a
       default member initializer) has its own class's access again */
    bool unrelated_access_context = false;
    Optional<sema::Class> access_enclosing_class() const;
    /* an implicit special member calls that of a base class subobject, which
       is of its own class ([class.protected]/1) */
    bool special_member_of_base = false;
    /* construct's argument is the result of a user-defined conversion: the
       constructor's parameter takes no other ([over.best.ics]/4) */
    bool second_conversion = false;
    /* temporaries being made for a reference binding (bounded) */
    uint32_t converting_binds = 0;
    bool virt_override = false, virt_final = false, virt_pure = false;
    /* the virtual functions declared, with their class, in order: a
       class's are its new slots at its closing } (dynamic_class_record) */
    struct DeclaredVirtual {
        sema::Class c;
        sema::Function f;
        /* the slot of a base's virtual table it overrides, or ~0u */
        uint32_t overrides = ~0u;
        SyntaxRef declaration = 0;
    };
    OwnedArray<DeclaredVirtual> declared_virtuals;
    /* whether base class subobject base of class k is at offset 0, k's
       layout not needed when k is c, whose primary base is primary; no
       value: not known before c's layout */
    Optional<bool> returned_at_start(Optional<sema::Class> k_class,
                                     sema::Class base, sema::Class c,
                                     Optional<sema::Field> primary_field) const;
    AnalysisResult dynamic_class_record(sema::Class c, SyntaxRef n);
    Optional<sema::Field> primary_base_choice(sema::Class c) const;
    sema::Function virtual_base_overrider(sema::Class c, sema::Class v,
                                          const VtableGroup &bg, uint32_t k,
                                          bool &ambiguous) const;
    AnalysisResult virtual_member(sema::Class c, sema::Function e,
                                  SyntaxRef declaration, TokenIndex id,
                                  bool virtual_specified);
    SemanticIndex vtable_pointer_store(sema::Class c, TokenIndex at);
    /* the destructor of c, its body empty or implicit, need not store c's
       virtual table pointer */
    bool destructor_vtable_store_unneeded(sema::Class c);
    /* whether the syntax is a virt-specifier or virt-specifier-seq
       ([class.mem]/1), and which */
    MemberTail member_tail(SyntaxRef node, uint32_t from) const;
    bool virt_specifier(SyntaxElement d, bool &override_, bool &final_) const;
    AnalysisResult parameter_declaration(ParameterDeclaration n,
                                         QualifiedType &type, bool &unnamed,
                                         TokenIndex &id,
                                         SyntaxElement &default_argument);
    /* cv-qualifiers added to a type: to an array's elements
       ([basic.type.qualifier]/3), none to a reference or a function type
       ([dcl.ref]/1, [dcl.fct]/7) */
    QualifiedType add_cv(QualifiedType t, Qualifiers cv);
    /* blocked: P adds a cv-qualifier at a level below one A's chain
       cannot make const ([conv.qual]/3), so no qualification conversion
       leads from A to any deduced A */
    QualifiedType qualified_argument(QualifiedType p, QualifiedType a,
                                     bool &blocked);
    AnalysisResult pointer_qualifier(SyntaxRef op, TokenIndex t,
                                     QualifiedType &type);

    AnalysisResult init_declarator(SyntaxRef declaration, SyntaxElement item,
                                   const Specified &s, bool definition);

    /* [basic.link], [basic.scope.declarative]: the name of a declarator
       declared at global namespace scope, or redeclared; the entity */
    AnalysisResult declare(SyntaxRef declaration, TokenIndex id,
                           Entity::Kind kind, QualifiedType type,
                           const Specified &s,
                           ExceptionSpecification exceptions, bool definition,
                           bool initialized,
                           Optional<sema::Declared> &declared_entity);
    void declare_new_entity(SyntaxRef declaration, Entity::Kind kind,
                            QualifiedType type,
                            const ExceptionSpecification &exceptions,
                            bool definition, uint32_t name, sema::Scope scope,
                            Entity::Linkage implied, bool const_object,
                            Optional<sema::Declared> overloads,
                            Optional<sema::Declared> held_name,
                            Optional<sema::Declared> using_tail,
                            Optional<sema::Declared> hides,
                            Optional<sema::Declared> &declared_entity);
    AnalysisResult declare_redeclaration(
        SyntaxRef declaration, TokenIndex id, Entity::Kind kind,
        QualifiedType &type, const Specified &s,
        const ExceptionSpecification &exceptions, bool definition,
        sema::Declared prior, Optional<sema::Declared> overloads,
        Entity::Linkage implied, bool in_unnamed,
        Optional<sema::Declared> &declared_entity);
    AnalysisResult find_prior_declaration(SyntaxRef declaration, TokenIndex id,
                                          Entity::Kind kind, QualifiedType type,
                                          const Specified &s, bool definition,
                                          uint32_t name, bool qualified,
                                          sema::Scope &scope,
                                          Optional<sema::Declared> &prior);
    AnalysisResult declare_variable_rules(SyntaxRef declaration, TokenIndex id,
                                          Entity::Kind kind, QualifiedType type,
                                          const Specified &s, bool &definition,
                                          bool initialized, uint32_t name,
                                          bool qualified, bool block,
                                          const struct Type &record,
                                          bool is_reference);

    /* ---- the semantic tree (sema/semantic-tree.cpp) ---- */
    /* a node for the expression m is now */
    SemanticIndex
    expression_node(SemanticNode::Kind kind, const ExpressionMeaning &m,
                    TokenIndex at, NodeSlot a = {}, NodeSlot b = {},
                    uint8_t op = 0,
                    const NodeOperands *operands = &no_node_operands);
    /* the same with op an enumerator (a ConversionKind, an operator, ...) */
    template <typename Op>
        requires __is_enum
    (Op) SemanticIndex
        expression_node(SemanticNode::Kind kind, const ExpressionMeaning &m,
                        TokenIndex at, NodeSlot a, NodeSlot b, Op op)
    {
        return expression_node(kind, m, at, a, b, static_cast<uint8_t>(op));
    }
    /* m's node, converted to what m now is; step: the base class a
       conversion between a class and a base goes through */
    void converted(ExpressionMeaning &m, ConversionKind kind,
                   Optional<sema::Field> step_field = {});
    SemanticIndex
    statement_node(SemanticNode::Kind kind, TokenIndex at, NodeSlot a = {},
                   NodeSlot b = {}, NodeSlot c = {}, NodeSlot d = {},
                   const NodeOperands *operands = &no_node_operands);
    TokenIndex first_token(SyntaxElement c) const;

    /* ---- expressions ([expr]) ---- */
    /* [expr.pre]: an expression's type, value category and value; the
       expression is recorded in expressions */
    AnalysisResult expression(SyntaxElement e, ExpressionMeaning &m);
    AnalysisResult expression_kind(SyntaxElement e, ExpressionMeaning &m);
    /* [expr.prim.literal], [lex.literal] */
    AnalysisResult literal(TokenIndex t, ExpressionMeaning &m);
    AnalysisResult real_literal(TokenIndex t, ExpressionMeaning &m);
    /* [lex.string]: the string literal token t (its suffix, if any, not
       counted), false if its element type is none analysis has */
    bool string_literal_meaning(TokenIndex t, ExpressionMeaning &m);
    /* a constant prvalue of the fundamental type with the value, at the
       token at, with its node */
    ExpressionMeaning integer_constant(FundamentalType type, uint64_t value,
                                       TokenIndex at);
    /* [ext.gnu] an imaginary constant: a numeric literal suffixed i or j */
    bool imaginary_literal(TokenIndex t) const;
    /* [expr.prim.id.unqual] */
    AnalysisResult id_expression(TokenIndex t, ExpressionMeaning &m);
    /* [expr.prim.id.qual] */
    AnalysisResult qualified_id(QualifiedId n, ExpressionMeaning &m);
    AnalysisResult qualified_template_id(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult
    member_template_specialization(SyntaxRef n, SyntaxElement id, TokenIndex t,
                                   OwnedArray<TemplateRef> &group,
                                   Optional<sema::Declared> &e,
                                   bool class_member_access = false);
    /* [namespace.udecl]: the qualified-ids naming a member through a
       member using-declaration, by token, and their naming class, whose
       access the declaration gives */
    struct UsingNamed {
        TokenIndex at = 0;
        EntityIndex naming = 0;
    };
    OwnedArray<UsingNamed> using_named_members;
    /* [class.access.base]/6: a set with a static function named in a class
       (*this) does not convert to here (naming; 0: it does): an error when
       the call chooses a non-static one */
    OwnedArray<UsingNamed> inaccessible_objects;
    bool inaccessible_object(TokenIndex t) const;
    void note_object_access(TokenIndex t, sema::Class object, sema::Class base);
    Optional<sema::Class> using_naming_class(TokenIndex t) const;
    /* C::operator T: the conversion function of C to T */
    AnalysisResult qualified_conversion_function(QualifiedId n,
                                                 SyntaxElement conversion,
                                                 sema::Class c,
                                                 ExpressionMeaning &m);
    AnalysisResult class_member_value(SyntaxRef n, TokenIndex t,
                                      sema::Declared e, sema::Class naming,
                                      ExpressionMeaning &m);
    /* [expr.prim.id]: the expression that names the entity e, found by
       lookup of the identifier t */
    AnalysisResult address_parameter(TokenIndex t, sema::Declared parameter,
                                     ExpressionMeaning &m);
    /* how lookup found a class member's name: the scope whose binding it
       selected and the class it was looked up in ([class.access.base]/5's
       N); empty for a name not found in a class */
    struct FoundAs {
        Optional<sema::Scope> bound_in;
        Optional<sema::Class> naming;
        Optional<sema::Scope> reachable_in;
        /* the scope the name was found bound in (LookupResult::found_in) */
        Optional<sema::Scope> found_in;
    };
    bool parenthesized_decltype_operand(TokenIndex t) const;
    AnalysisResult named_entity(TokenIndex t, sema::Declared e_declared,
                                ExpressionMeaning &m, bool record_use = true,
                                FoundAs found_as = {});
    /* [expr.prim.this] */
    AnalysisResult function_this(TokenIndex t, ExpressionMeaning &m);
    bool this_outside_local_class() const;
    AnalysisResult ext_vector_components(SyntaxRef n, TokenIndex name,
                                         const char *text, size_t length,
                                         ExpressionMeaning &m);
    AnalysisResult ext_vector_component(SyntaxRef n, TokenIndex name,
                                        ExpressionMeaning &m);
    bool vector_element(const ExpressionMeaning &m) const;
    void keep_restrict_this(QualifiedType variable, ExpressionMeaning &m);
    AnalysisResult this_pointer(TokenIndex t, ExpressionMeaning &m);
    /* *this, an lvalue ([expr.unary.op]/1); own: the function's own this
       (function_this), not a lambda's captured one */
    AnalysisResult this_object(TokenIndex t, ExpressionMeaning &m,
                               bool own = false);

    /* ---- lambda expressions ([expr.prim.lambda], lambda-*.cpp,
       closure-type.cpp) */
    enum class CaptureDefault : uint8_t { None, Copy, Reference };
    /* an entity a lambda captures ([expr.prim.lambda.capture]): a
       variable (0: this), by reference or not (*this: star_this), the
       closure's member for it, and an init-capture's initialization (its
       variable then) */
    struct CaptureRecord {
        EntityIndex variable = 0, member = 0;
        bool by_reference = false, star_this = false, init_capture = false;
        /* the entity is not odr-usable where the closure object is made
           (reported, variable_capture): not named there again */
        bool not_odr_usable = false;
        TokenIndex at = 0;
        SemanticIndex initialization;
        /* an init-capture pack's name (its variables, or none, follow) */
        uint32_t pack_name = 0;
    };
    /* a lambda-expression whose compound-statement is analysed: its closure
       type, function call operator, the function of the context it is in,
       its capture-default, whether it is mutable, the type of this in that
       context (none if it has no this) and its captures,
       lambda_captures[first_capture ..] */
    struct LambdaContext {
        sema::Class closure;
        Optional<sema::Function> call;
        Optional<sema::Function> enclosing_function;
        /* with no enclosing function: the class of the default member
           initializer it appears in (function_context::this_class) */
        Optional<sema::Class> enclosing_class;
        CaptureDefault default_capture = CaptureDefault::None;
        bool mutable_ = false, constexpr_ = false, immediate = false;
        /* [temp.variadic]/2: the name of a parameter pack of no elements */
        uint32_t empty_pack = 0;
        /* P1169R4: static before the body (no captures, not mutable) */
        bool static_ = false;
        /* the closure's members are made: a capture the body would add
           is not supported (a generic lambda's specialization) */
        bool sealed = false;
        /* a capture was ill-formed (reported): the body is analysed for
           its own errors, as clang does, and the lambda fails after it */
        bool capture_ill_formed = false;
        QualifiedType enclosing_this;
        SyntaxRef at = 0;
        uint32_t first_capture = 0;
    };
    OwnedArray<LambdaContext> lambdas;
    OwnedArray<CaptureRecord> lambda_captures;
    /* the lambda whose lambda-declarator is analysed (names in it have the
       types of the members that would capture them) */
    Optional<LambdaContext &> declaring_lambda;
    /* the lambda whose lambda-declarator is analysed: its noexcept-specifier
       sees the captures as declaring_lambda's do */
    Optional<LambdaContext &> declarator_lambda;
    bool declared_view_used = false;
    /* the closure type of a lambda-expression in a default member
       initializer, which each constructor's analysis of the initializer
       uses (one type, [class.mem]/10) and the captures it made (this) */
    /* what kept closures are filed under: a member's entity, or (reuse) a
       deduction's or declaration's syntax node; empty when neither */
    struct ClosureKey {
        uint32_t number = 0;
        bool reuse = false;
        bool operator==(const ClosureKey &) const = default;
        explicit operator bool() const
        {
            return number != 0 || reuse;
        }
        static ClosureKey of_entity(EntityIndex e)
        {
            return {.number = e.index(), .reuse = false};
        }
        static ClosureKey of_node(NodeIndex n)
        {
            return {.number = n.index(), .reuse = true};
        }
    };
    struct MemberClosure {
        SyntaxRef lambda = 0;
        sema::Class closure;
        ClosureKey member;
        uint32_t first_capture = 0, capture_count = 0;
    };
    OwnedArray<MemberClosure> member_closures;
    OwnedArray<CaptureRecord> member_closure_captures;
    /* [over.match.class.deduct]: the arguments of a class template
       argument deduction are analysed to deduce the class and again to
       initialize it: a lambda-expression among them is one closure type,
       the one the deduction found (its closure is kept in member_closures,
       under this key (a node's, not an entity's), while the expression is
       analysed); empty when none */
    ClosureKey closure_reuse;
    /* while one lives, the lambda-expressions analysed are those of the
       deduction at `node`; the closures kept are forgotten after it */
    struct DeductionClosures {
        SemanticAnalysis &analysis;
        ClosureKey saved;
        explicit DeductionClosures(SemanticAnalysis &a)
            : analysis(a), saved(a.closure_reuse)
        {
        }
        DeductionClosures(const DeductionClosures &) = delete;
        DeductionClosures &operator=(const DeductionClosures &) = delete;
        /* a deduction within another's initializer keeps its closures
           under the outer one, which analyses it again */
        void keep(NodeIndex node)
        {
            if (!analysis.closure_reuse)
                analysis.closure_reuse = ClosureKey::of_node(node);
        }
        ~DeductionClosures()
        {
            if (analysis.closure_reuse == saved)
                return;
            OwnedArray<MemberClosure> &kept = analysis.member_closures;
            size_t count = 0;
            for (size_t i = 0; i < kept.size(); i++)
                if (kept[i].member != analysis.closure_reuse)
                    kept[count++] = kept[i];
            kept.resize(count);
            analysis.closure_reuse = saved;
        }
    };
    /* a generic lambda's closure: what its specializations' bodies need of
       the lambda-expression, and the captures it made */
    struct GenericClosure {
        Optional<sema::Class> closure;
        Optional<sema::Function> enclosing_function;
        Optional<sema::Class> enclosing_class;
        CaptureDefault default_capture = CaptureDefault::None;
        bool mutable_ = false, static_ = false;
        QualifiedType enclosing_this;
        uint32_t first_capture = 0, capture_count = 0;
    };
    OwnedArray<GenericClosure> generic_closures;
    /* the enclosing member function's this type while a generic lambda's
       specialization's lambda-declarator is analysed (function_this) */
    QualifiedType specializing_lambda_this;
    /* [expr.prim.this]/2: the type of this in the declarator of a
       non-static member function after its cv-qualifier-seq, while its
       trailing-return-type is analysed; none elsewhere */
    QualifiedType declarator_this;
    /* the declarator analysed now is a static member function's, its
       trailing-return-type among them ([over.call.func]/3) */
    bool declarator_static_member = false;
    /* the identifier of the alias-declaration whose defining-type-id is
       analysed now ([basic.scope.pdecl]/3: not declared before its end) */
    uint32_t declaring_alias = 0;
    /* this has only its type here: an unevaluated operand of such a
       declarator */
    bool in_declarator_with_this() const
    {
        return unevaluated && declarator_this.unqualified() &&
               !function_state.this_entity;
    }
    /* the class whose non-static member function the declarator analysed
       now declares (qualifier: its declarator-id's), else none */
    Optional<sema::Class>
    declarator_member_class(SyntaxRef declaration,
                            Optional<sema::Scope> qualifier) const;
    OwnedArray<CaptureRecord> generic_closure_captures;
    /* [expr.prim.lambda.capture]/7: the entities and this a generic
       lambda's body names that its capture-default captures */
    AnalysisResult
    implicit_captures(SyntaxRef n, LambdaContext &l,
                      const OwnedArray<ParameterMeaning> &parameters);
    bool
    odr_use_in_statement(TokenIndex t, TokenIndex first, TokenIndex end,
                         const OwnedArray<ParameterMeaning> &parameters) const;
    /* [basic.def.odr]/4: a name in a lambda's body of a local variable
       usable in constant expressions is an odr-use, so a capture, unless
       its value is read (lvalue-to-rvalue conversion); named by an entity
       node until the body is analysed: operand_value marks the node read,
       resolve_pending_uses captures the rest and rewrites their nodes */
    struct PendingUse {
        SemanticIndex node;
        EntityIndex variable = 0;
        TokenIndex at = 0;
        size_t lambda_depth = 0;
        /* the call operator's this parameter, which the access is made
           through after the body */
        Optional<sema::Declared> this_entity;
        bool read = false;
        /* [basic.def.odr]/9: named in function `function` (a local
           class's member), where the variable is not odr-usable: an
           odr-use is ill-formed (resolve_not_odr_usable_uses) */
        Optional<sema::Function> not_odr_usable_in;
    };
    OwnedArray<PendingUse> pending_uses;
    AnalysisResult resolve_not_odr_usable_uses(sema::Function function);
    /* the name being analysed is the capture's own initialization
       ([expr.prim.lambda.capture]/15): an odr-use */
    bool forced_odr_use = false;
    AnalysisResult resolve_pending_uses(LambdaContext &l);
    bool local_reachable(Optional<sema::Function> owner_function) const;
    AnalysisResult variable_capture(SyntaxRef n, LambdaContext &l,
                                    sema::Declared e_declared, TokenIndex name,
                                    bool by_reference);
    AnalysisResult pack_capture(SyntaxRef n, LambdaContext &l, TokenIndex name,
                                bool by_reference);
    /* the elements of the array lvalue a (of array type type) each
       initialized from the corresponding element, an initializer_list
       node: an array captured by copy ([expr.prim.lambda.capture]/15) */
    AnalysisResult copy_array(SyntaxRef at, TokenIndex t,
                              ExpressionMeaning array, QualifiedType type,
                              SemanticIndex &node);
    /* the capture of local variable e named at t in the current lambda's
       body, and the access to its member (the odr-use of e) */
    AnalysisResult capture_variable(LambdaContext &l, TokenIndex t,
                                    sema::VariableOrBinding e,
                                    ExpressionMeaning &m);
    /* the lambda whose compound-statement is analysed now (its body, not a
       local class's member function in it), if any */
    Optional<LambdaContext &> current_lambda();
    AnalysisResult lambda_expression(LambdaExpression n, ExpressionMeaning &m);
    AnalysisResult lambda_expression_analysed(LambdaExpression n,
                                              ExpressionMeaning &m);
    bool names_init_capture(SyntaxElement part, const LambdaContext &l) const;
    bool may_name_unbound_declaration(TokenIndex t, uint32_t name) const;
    AnalysisResult
    lambda_default_arguments(SyntaxRef n, sema::Function f,
                             const OwnedArray<ParameterMeaning> &list);
    AnalysisResult lambda_gnu_attributes(SyntaxRef part);
    AnalysisResult lambda_call_type(SyntaxRef n, SyntaxRef d, LambdaContext &l,
                                    QualifiedType &type,
                                    OwnedArray<ParameterMeaning> &parameters);
    /* [ext:clang_blocks] a block literal: a lambda's closure that
       captures by copy, as a block pointer to its call operator's type */
    AnalysisResult clang_block_literal(ClangBlockLiteral n,
                                       ExpressionMeaning &m);
    AnalysisResult lambda_body(SyntaxRef n, SyntaxElement body,
                               LambdaContext &l,
                               OwnedArray<ParameterMeaning> &parameters,
                               OwnedArray<CaptureRecord> &captures);
    AnalysisResult generic_lambda(SyntaxRef n, SyntaxRef list,
                                  SyntaxRef declarator, LambdaContext &l,
                                  bool has_capture, ExpressionMeaning &m);
    AnalysisResult
    lambda_specialization(SyntaxRef n, bool body, QualifiedType &type,
                          Optional<sema::Function> specialization);
    AnalysisResult lambda_introducer(LambdaIntroducer n, LambdaContext &l);
    AnalysisResult lambda_captures_of(SyntaxRef n,
                                      OwnedArray<SyntaxElement> &out);
    AnalysisResult init_capture(InitCapture n, LambdaContext &l,
                                CaptureRecord &record);
    /* the current lambda's init-captures' variables, bound in its
       function parameter scope */
    AnalysisResult bind_init_captures(sema::Scope scope);
    /* [expr.prim.lambda.capture]/10, /12: the type of the member that
       captures an entity of type t */
    AnalysisResult capture_type(SyntaxRef at, QualifiedType t,
                                bool by_reference, QualifiedType &type);
    /* the type of local entity e where a lambda-expression is: an
       enclosing lambda's member when that lambda captures it by copy */
    QualifiedType enclosing_capture_type(sema::Declared e_declared,
                                         size_t count, size_t end) const;
    /* class c's members one range of class_members again
       (class-specifier.cpp) */
    void make_members_contiguous(sema::Class c);
    /* [class.mem]: class c's next non-static data member, name (0: unnamed,
       as a capture's, [expr.prim.lambda.capture]/10) of type type */
    sema::Field make_data_member(sema::Class c, uint32_t name,
                                 QualifiedType type);
    /* [basic.stc.auto]: a variable of scope with automatic storage duration
       (a parameter, a local the analysis makes), name 0 if unnamed */
    sema::Variable make_automatic_variable(sema::Scope scope, uint32_t name,
                                           QualifiedType type);
    /* the entity e of an enclosing function named at t in the body: its
       capture's member ([expr.prim.lambda.capture]/11) */
    bool captured_by_name(sema::VariableOrBinding e);
    bool reference_entity(sema::VariableOrBinding e) const;
    bool names_nonstatic_member(sema::Declared e);
    AnalysisResult captured_entity(TokenIndex t, sema::VariableOrBinding e,
                                   ExpressionMeaning &m, bool &deferred,
                                   bool &plain);
    /* this in the body: the captured this ([expr.prim.lambda.capture]/12) */
    AnalysisResult captured_this(TokenIndex t, ExpressionMeaning &m);
    /* member of the closure object, through the call operator's this */
    AnalysisResult closure_member(TokenIndex t, sema::Field member,
                                  ExpressionMeaning &m);
    /* the closure object: each capture's member initialized in the
       lambda-expression's context ([expr.prim.lambda.capture]/15) */
    AnalysisResult closure_object(LambdaContext &l,
                                  const OwnedArray<CaptureRecord> &captures,
                                  ExpressionMeaning &m);
    /* the closure type c complete after the body: its layout, special
       members and, for a lambda without a lambda-capture, the conversion
       function */
    AnalysisResult closure_class(sema::Class c, SyntaxRef n, bool has_capture);
    /* [expr.prim.lambda.closure]/7: the conversion function to pointer to
       function of a lambda without captures, and the static member
       function it returns */
    /* [expr.call]/14: a call's type and category from its result type */
    void call_result(QualifiedType result, ExpressionMeaning &m) const;
    AnalysisResult immediate_invocation(SyntaxRef n, ExpressionMeaning &m);
    /* [expr.prim.id]/3: node, an operand that is no call's callee, names an
       immediate function outside an immediate function context */
    AnalysisResult immediate_function_named(SyntaxRef n, SemanticIndex node);
    /* [expr.const]/18: the function being analysed is immediate-escalating
       and becomes immediate (well-formed); unsupported for a lambda's;
       ill-formed for any other */
    AnalysisResult immediate_escalation(SyntaxRef n, const char *rule,
                                        const char *label);
    AnalysisResult closure_conversion(
        sema::Class c, sema::Function call, SyntaxRef n,
        Optional<Optional<sema::Declared> &> out_conversion = {});
    AnalysisResult generic_closure_conversion(sema::Class c, QualifiedType to,
                                              SyntaxRef at,
                                              ExpressionMeaning &m);
    /* [expr.prim.paren] */
    AnalysisResult parenthesized(SyntaxRef n, ExpressionMeaning &m);
    /* [expr.unary] */
    AnalysisResult unary(SyntaxRef n, ExpressionMeaning &m);
    bool parenthesized_type_name(SyntaxElement e, QualifiedType &type);
    AnalysisResult size_of(SyntaxRef n, bool alignment, ExpressionMeaning &m,
                           bool data_size = false);
    AnalysisResult pack_size(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult sized_operand(SyntaxRef n, bool alignment,
                                 QualifiedType operand);
    AnalysisResult increment(SyntaxRef n, SyntaxElement operand, bool decrement,
                             bool postfix, ExpressionMeaning &m);
    /* ... of the operand analysed as m (syntax operand, if it has one),
       the operator at the token at */
    AnalysisResult increment_of(SyntaxRef n, TokenIndex at,
                                SyntaxElement operand, bool decrement,
                                bool postfix, ExpressionMeaning &m);
    /* [expr.unary.op]/1, [over.unary]: *m, as increment_of */
    AnalysisResult indirection_of(SyntaxRef n, TokenIndex at,
                                  SyntaxElement operand, ExpressionMeaning &m);
    /* [expr.post] */
    AnalysisResult postfix(SyntaxRef n, ExpressionMeaning &m);
    /* [expr.ref]: E1.E2 and E1->E2 */
    AnalysisResult member_reference(SyntaxRef n, ExpressionMeaning &m);
    /* [expr.ref]/1-/4: the object expression of the class member access n,
       its glvalue (of scalar type when scalar_allowed: a pseudo-destructor's) */
    AnalysisResult member_object(SyntaxRef n, bool arrow, bool scalar_allowed,
                                 ExpressionMeaning &m);
    /* [expr.prim.id.dtor] (destructor-call.cpp): the unqualified-id
       ~type-name an id-expression ends in, else nothing; the call n whose
       postfix-expression names a destructor or a pseudo-destructor; the
       type of ~type-name's type-name looked up in a scope (in_scope; 0 is
       then the global namespace), else in the context, found if it names a type; scalar types */
    SyntaxElement destructor_id(SyntaxElement id) const;
    AnalysisResult called_destructor(TokenIndex at, sema::Class c,
                                     Optional<sema::Declared> &destructor);
    AnalysisResult destructor_call(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult destructor_type_name(SyntaxRef n, SyntaxElement name,
                                        bool in_scope, sema::Scope scope,
                                        TypeIndex &type, bool &found);
    bool scalar_type(TypeIndex t) const;
    /* [expr.cast], [expr.type.conv] */
    AnalysisResult cast(SyntaxRef n, ExpressionMeaning &m);
    /* the conversion of m to to by the casts in kinds (cast_kinds: the
       cast notation's, [expr.cast]/4, or one named cast's) */
    AnalysisResult explicit_conversion(SyntaxRef at, QualifiedType to,
                                       ExpressionMeaning &m,
                                       CastKinds kinds = any_cast);
    /* ill-formed: no cast in kinds performs the conversion */
    AnalysisResult no_cast(SyntaxRef at, CastKinds kinds);
    /* explicit_conversion's pointer to pointer conversions */
    AnalysisResult pointer_conversion(SyntaxRef at, QualifiedType to,
                                      ExpressionMeaning &m, CastKinds kinds);
    /* ... to a reference: the glvalue m through a pointer to it */
    AnalysisResult reference_cast(SyntaxRef at, QualifiedType to,
                                  ExpressionMeaning &m, CastKinds kinds);
    /* ... of a class by its conversion function ([over.match.ref]) */
    AnalysisResult reference_by_conversion_function(SyntaxRef at,
                                                    QualifiedType to,
                                                    ExpressionMeaning &m,
                                                    bool &converted);
    /* ... to a pointer to member ([expr.static.cast]/12) */
    AnalysisResult member_pointer_cast(SyntaxRef at, QualifiedType to,
                                       ExpressionMeaning &m, CastKinds kinds);
    /* ... between pointers to classes related by derivation */
    AnalysisResult class_pointer_cast(SyntaxRef at, QualifiedType to,
                                      ExpressionMeaning &m, CastKinds kinds,
                                      bool &handled);
    /* [expr.mul] to [expr.log.or] */
    AnalysisResult binary(SyntaxRef n, ExpressionMeaning &m);
    bool arithmetic_or_enumeration(QualifiedType t) const;
    /* E1 op E2 of the operands analysed (their syntax, none for operands
       [stmt.ranged]/1 makes): an operator function ([over.binary]) or the
       built-in operator */
    AnalysisResult binary_of(SyntaxRef n, TokenIndex at,
                             PreprocessingOpOrPunc op,
                             SyntaxElement left_syntax, ExpressionMeaning &left,
                             SyntaxElement right_syntax,
                             ExpressionMeaning &right, ExpressionMeaning &m);
    AnalysisResult builtin_binary(SyntaxRef n, TokenIndex at,
                                  PreprocessingOpOrPunc op,
                                  ExpressionMeaning &left,
                                  ExpressionMeaning &right,
                                  ExpressionMeaning &m);
    AnalysisResult binary_built(AnalysisResult r, TokenIndex at,
                                PreprocessingOpOrPunc op,
                                const ExpressionMeaning &left,
                                const ExpressionMeaning &right,
                                ExpressionMeaning &m);
    bool vectors_compatible(QualifiedType a, QualifiedType b) const;
    bool vector_scalar_fits(const ExpressionMeaning &scalar,
                            QualifiedType element, bool &fits) const;
    AnalysisResult vector_against_zero(SyntaxRef n, TokenIndex at,
                                       PreprocessingOpOrPunc op,
                                       ExpressionMeaning &v,
                                       ExpressionMeaning &m);
    AnalysisResult vector_logical_not(SyntaxRef n, TokenIndex at,
                                      ExpressionMeaning &m);
    AnalysisResult vector_logical(SyntaxRef n, TokenIndex at,
                                  PreprocessingOpOrPunc op,
                                  ExpressionMeaning &left,
                                  ExpressionMeaning &right,
                                  ExpressionMeaning &m);
    AnalysisResult vector_binary(SyntaxRef n, TokenIndex at,
                                 PreprocessingOpOrPunc op,
                                 ExpressionMeaning &left,
                                 ExpressionMeaning &right,
                                 ExpressionMeaning &m);
    AnalysisResult arithmetic(SyntaxRef n, PreprocessingOpOrPunc op,
                              ExpressionMeaning &left, ExpressionMeaning &right,
                              ExpressionMeaning &m);
    bool class_operand(const ExpressionMeaning &m) const;
    AnalysisResult comparison(SyntaxRef n, PreprocessingOpOrPunc op,
                              ExpressionMeaning &left, ExpressionMeaning &right,
                              ExpressionMeaning &m);
    /* [expr.spaceship]: the built-in three-way comparison of operands
       that are prvalues */
    AnalysisResult three_way_comparison(SyntaxRef n, ExpressionMeaning &left,
                                        ExpressionMeaning &right,
                                        ExpressionMeaning &m);
    /* [expr.type]/3: the composite pointer type of two operands, one a
       pointer and the other a pointer or a null pointer constant, both
       converted to it; unsupported where analysis has no rule */
    /* whether the class's bases are known: it is complete, or a plain
       class declared only (no template's specialization) */
    bool known_bases(sema::Class c) const;
    AnalysisResult composite_pointer_type(SyntaxRef at, ExpressionMeaning &a,
                                          ExpressionMeaning &b);
    /* [expr.cond] */
    AnalysisResult conditional(SyntaxRef n, ExpressionMeaning &m);
    /* [ext:gnu_conditional_omitted] a ? : c */
    AnalysisResult gnu_conditional_omitted(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult noexcept_operator(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult clang_type_trait(SyntaxRef n, ExpressionMeaning &m);
    /* [meta.rel] is_convertible; known false when analysis cannot tell */
    bool convertible_types(SyntaxRef n, QualifiedType from, QualifiedType to,
                           SemanticIndex &node, bool &known);
    /* what a constructibility trait asks of T t(a...) */
    enum class ConstructionTrait : uint8_t { Possible, Nothrow, Trivial };
    /* [meta.unary.prop] is_constructible and is_nothrow_constructible
       (ext/clang/constructible-traits.cpp): the analysis of T t(declval<
       Args>()...); */
    AnalysisResult clang_constructible_trait(SyntaxRef n,
                                             ConstructionTrait asked,
                                             ExpressionMeaning &m);
    AnalysisResult constructible_types(SyntaxRef n, QualifiedType t,
                                       CheckedSpan<const QualifiedType> types,
                                       ConstructionTrait asked, bool &value);
    bool class_destructible(sema::Class c, bool &throws) const;
    bool default_initializer_pending(sema::Class c) const;
    bool same_or_derived_class(const ExpressionMeaning &a, sema::Class c);
    /* [except.spec]/8-9 of the implicit constructor f; known is false
       when it cannot be told */
    bool implicit_constructor_throws(sema::Function f, bool &known);
    bool default_initializer_throws(sema::Field e, bool &throws);
    /* declval<T>() as an expression */
    ExpressionMeaning declval_meaning(QualifiedType given);
    /* [ext:clang_type_traits] the answer of the trait of one type-id
       numbered which (ext/clang/unary-traits.inc) for the non-dependent
       t; false if the analysis has none */
    bool unary_trait(int which, QualifiedType t, int64_t &value);
    /* ext/clang/class-traits.cpp: the traits that ask about a class */
    bool class_property_trait(int which, QualifiedType t, bool &answer);
    bool pod_before_cxx11(sema::Class c, bool &answer);
    AnalysisResult clang_synthesizes_from_spaceship(SyntaxRef n,
                                                    PreprocessingOpOrPunc op,
                                                    ExpressionMeaning &m);
    void member_declaring_fields(sema::Class c,
                                 OwnedArray<sema::Field> &out) const;
    bool gnu_member_trait(int which, sema::Class c, bool &answer);
    bool incomplete_class_trait(int which, QualifiedType t);
    bool selected_equality(sema::Class c, Optional<sema::Declared> &f);
    bool incomplete_class_answer(int which, QualifiedType t, int64_t &value);
    bool standard_layout_class(sema::Class c, bool &answer);
    bool relocatable_type(QualifiedType t, bool cpp26, bool &known);
    bool class_head_has_trivial_abi(SyntaxRef head) const;
    bool names_trivial_abi(SyntaxElement attributes) const;
    void require_parameter_destructors(const uint32_t *parameters,
                                       size_t count);
    bool unique_representation(QualifiedType t, bool &answer,
                               bool check_copyable = true);
    bool class_or_referenced_class(QualifiedType t) const;
    bool unique_class_extent(sema::Class c, bool &unique, uint64_t &extent,
                             bool check_copyable = true);
    bool layout_compatible(QualifiedType a, QualifiedType b, bool &known);
    AnalysisResult clang_layout_compatible_trait(SyntaxRef n,
                                                 ExpressionMeaning &m);
    void base_classes_of(sema::Class c, OwnedArray<sema::Class> &out) const;
    bool
    virtual_assignment_may_be_overridden_implicitly(sema::Class c,
                                                    sema::Function e) const;
    void layout_member_types(sema::Class c, OwnedArray<TypeIndex> &out);
    bool first_data_class(sema::Class c, Optional<sema::Declared> &owner) const;
    AnalysisResult clang_base_of_trait(SyntaxRef n, bool virtual_base,
                                       ExpressionMeaning &m,
                                       bool interconvertible = false);

    /* the classes of c's mutable members (arrays too): their copy is made
       from a non-const object, so a T& constructor is not set aside */
    bool class_trivially_copyable(sema::Class c) const;
    bool trivial_or_deleted_destructor(sema::Class c) const;
    /* whether an analysed operation calls a function (assignable-traits.cpp) */
    enum class Triviality : uint8_t { Trivial, NotTrivial, Unknown };
    Triviality operation_triviality(SemanticIndex node) const;
    bool offsetof_member(sema::Class c, uint32_t name, uint64_t at,
                         OwnedArray<sema::Declared> &found, uint64_t &offset);
    AnalysisResult gnu_offsetof(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult clang_bit_cast(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult gnu_va_arg(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult read_through_ellipsis(SyntaxRef n, QualifiedType t,
                                         bool &kept);
    /* ---- ext/gnu/labels-as-values.cpp ---- */
    AnalysisResult gnu_label_address(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult gnu_computed_goto(SyntaxRef n, SemanticIndex &built);
    /* [ext:microsoft_seh] */
    AnalysisResult microsoft_seh_try_statement(MicrosoftSehTryStatement n);
    AnalysisResult microsoft_seh_leave_statement(MicrosoftSehLeaveStatement n);
    AnalysisResult check_indirect_gotos();
    /* ---- ext/gnu/asm-statement.cpp ---- */
    AnalysisResult gnu_asm_statement(GnuAsmStatement n, SemanticIndex &built);
    /* [dcl.asm] the namespace-scope asm-declaration */
    AnalysisResult asm_declaration(AsmDeclaration n);
    AnalysisResult gnu_asm_operand(GnuAsmOperand n, bool output,
                                   SemanticIndex &built);
    AnalysisResult clang_convertvector(SyntaxRef n, ExpressionMeaning &m);
    bool builtin_addressof_call(SyntaxRef n);
    bool builtin_shufflevector_call(SyntaxRef n);
    int vector_builtin_kind(uint32_t name);
    int vector_builtin_kind_of(uint32_t name);
    /* vector_builtin_kind's answers by name, plus one (0: not yet asked) */
    OwnedArray<int8_t> vector_builtin_kinds;

  public:
    static const char *x86_generic_builtin(uint8_t kind);

  private:
    AnalysisResult x86_generic_call(SyntaxRef n,
                                    const OwnedArray<SyntaxElement> &clauses,
                                    uint8_t kind, ExpressionMeaning &m);
    AnalysisResult nontemporal_access(SyntaxRef n,
                                      const OwnedArray<SyntaxElement> &clauses,
                                      bool store, ExpressionMeaning &m);
    AnalysisResult builtin_shufflevector(SyntaxRef n, ExpressionMeaning &m);
    bool builtin_complex_call(SyntaxRef n);
    AnalysisResult builtin_complex(SyntaxRef n, ExpressionMeaning &m);
    /* clang's type-generic bit counts: which one the function e is (1
       popcount, 2 clz, 3 ctz; 0 none), the check of a call's arguments,
       and its value in a constant evaluation */
    int bit_count_builtin(sema::Function e) const;
    AnalysisResult query_builtin_result(SyntaxRef n, sema::Function called,
                                        int which,
                                        const OwnedArray<SemanticIndex> &nodes,
                                        QualifiedType &result);
    AnalysisResult bit_count_arguments(SyntaxRef n, sema::Function called,
                                       const OwnedArray<SemanticIndex> &nodes);
    AnalysisResult
    va_list_builtin_result(SyntaxRef n, sema::Function called, int which,
                           const OwnedArray<SemanticIndex> &nodes);
    AnalysisResult overflow_builtin_result(
        SyntaxRef n, sema::Function called, const char *spelling, size_t length,
        const OwnedArray<SemanticIndex> &nodes, QualifiedType &result);
    AnalysisResult builtin_invoke(SyntaxRef n, sema::Function called,
                                  const OwnedArray<SyntaxElement> &written,
                                  const OwnedArray<ExpressionMeaning> &ops,
                                  ExpressionMeaning &m);
    AnalysisResult complex_result(SyntaxRef n,
                                  Optional<sema::Declared> called_declared,
                                  const OwnedArray<SemanticIndex> &nodes,
                                  QualifiedType &result);
    AnalysisResult launder_result(SyntaxRef n, sema::Function called,
                                  const OwnedArray<SemanticIndex> &nodes,
                                  QualifiedType &result);
    AnalysisResult clear_padding_result(SyntaxRef n, sema::Function called,
                                        const OwnedArray<SemanticIndex> &nodes,
                                        QualifiedType &result);
    AnalysisResult bswapg_result(SyntaxRef n, sema::Function called,
                                 const OwnedArray<SemanticIndex> &nodes,
                                 QualifiedType &result);
    AnalysisResult vtable_pointer_result(SyntaxRef n, sema::Function called,
                                         const OwnedArray<SemanticIndex> &nodes,
                                         QualifiedType &result);
    AnalysisResult align_result(SyntaxRef n, sema::Function called,
                                const OwnedArray<SemanticIndex> &nodes,
                                QualifiedType &result);
    AnalysisResult stdc_bits_result(SyntaxRef n, sema::Function called,
                                    const OwnedArray<SemanticIndex> &nodes,
                                    QualifiedType &result);
    AnalysisResult atomic_builtin_result(SyntaxRef n, sema::Function called,
                                         const OwnedArray<SemanticIndex> &nodes,
                                         QualifiedType &result);
    AnalysisResult builtin_addressof(SyntaxRef n, ExpressionMeaning &m);
    AnalysisResult clang_source_location(SyntaxRef n, ExpressionMeaning &m);
    /* [dcl.fct.def.general]/8: __func__, __FUNCTION__, __PRETTY_FUNCTION__ */
    AnalysisResult predefined_name(TokenIndex t, ExpressionMeaning &m);
    AnalysisResult clang_source_location_object(SyntaxRef n,
                                                ExpressionMeaning &m);
    /* a default argument's value is the call's: its source_location nodes
       are made while call_site_depth is up, and counted; a default
       argument that made some is wrapped (bind_call_site makes each call's
       copy).  source_location_at: the place they are bound to at once (a
       default member initializer: the constructor) */
    unsigned call_site_depth = 0;
    uint32_t call_site_nodes = 0;
    /* call_site_nodes where the default argument analysed began */
    uint32_t default_argument_site_nodes = 0;
    /* the source location builtins analysed so far */
    uint32_t source_location_uses = 0;
    /* define_defaulted_special_member is analysing a definition */
    bool defining_defaulted_member = false;
    /* [class.dtor]/11, [class.default.ctor]/4, [class.copy.ctor]/12: a
       special member defaulted on its first declaration is defined only
       when odr-used, so what its synthesized body uses is needed only
       once it is: while it is analysed (needs_deferred_by), the functions
       its body would need are kept here, and instantiate_pending passes
       each on when its member is needed.  Likewise what the initializer of
       an instantiated static data member uses ([temp.inst]/4) */
    struct DeferredNeed {
        EntityIndex by = 0, needed = 0;
    };
    Optional<sema::FunctionOrVariable> needs_deferred_by;
    /* [class.base.init]/11: default member initializers that bind a
       reference member to a temporary, an error once the defaulted
       constructor that uses them is needed */
    struct TemporaryReference {
        sema::Function constructor;
        SyntaxRef initializer;
        /* the declaration that first needs the constructor's definition */
        SyntaxRef needed_by;
    };
    static constexpr const char *temporary_reference_error =
        "a temporary expression bound to a reference member from a default "
        "member initializer is ill-formed";
    OwnedArray<TemporaryReference> temporary_references;
    void report_temporary_references();
    /* the next function body analysed is one of an instantiation not known
       to be used: its needs wait for its function's (analyse_function_body) */
    bool defer_next_body_needs = false;
    bool skip_unneeded_member_body = false;
    Optional<sema::Function> skipped_member_body;
    void defer_needs_of_instantiated_body(sema::Function f);
    bool virtual_table_needed(sema::Class c) const;
    /* [over.match.ref]/1.1: the reference being bound is
       direct-initialized */
    bool direct_reference_binding = false;
    /* the node of the object the latest non-array new-expression
       initializes: its construction needs no destructor */
    SemanticIndex new_object_made;
    OwnedArray<DeferredNeed> deferred_needs;
    /* ... by needed */
    mutable RecordChains deferred_needs_by_needed;
    void mark_needed(sema::FunctionOrVariable function);
    bool pass_deferred_needs();
    bool emitted_functions_needed();
    /* OPTIMIZATION: what emitted_functions_needed can learn from each of
       the prefix's candidates, asked once at the prefix's end
       (note_inert_candidates): a unit skips an inert one while its record
       is the prefix's */
    enum class Inert : uint8_t {
        No,
        Always,
        /* an inline function: only an explicit instantiation definition
           makes it one the unit emits */
        WithoutExplicitDefinitions,
    };
    bool inert_here(sema::Declared f) const
    {
        if (f.index().index() >= emitted_inert.size())
            return false;
        Inert inert = emitted_inert[f];
        if (inert == Inert::No || !entity_table.unchanged_in_base(f))
            return false;
        return inert == Inert::Always ||
               !entity_table.has_explicit_definitions();
    }
    bool static_member_destructor_needed(QualifiedType type);
    bool deleting_destructor_needs(sema::Class c, sema::Function destructor);
    /* set by a default member initializer that is ill-formed: an error of
       the class itself ([class.mem]/6), not a reason a defaulted
       constructor is deleted */
    bool member_initializer_failed = false;
    TokenIndex source_location_at = 0;
    SemanticIndex wrap_call_site(SemanticIndex node, TokenIndex at,
                                 uint32_t nodes_before);
    SemanticIndex bind_call_site(SemanticIndex node, TokenIndex call);
    AnalysisResult clang_atomic_type(SyntaxRef n, QualifiedType &type);
    uint64_t atomic_layout(QualifiedType value, bool alignment) const;
    /* [ext:clang_pack_indexing] */
    AnalysisResult pack_index(SyntaxRef n, uint32_t &element, bool &dependent);
    AnalysisResult pack_index_type(SyntaxRef n, QualifiedType &type,
                                   Qualifiers &cv);
    AnalysisResult pack_index_expression(SyntaxRef n, ExpressionMeaning &m);
    /* whether a pack index names a template template-parameter pack's
       element */
    bool pack_index_template_parameter(SyntaxRef n, uint32_t element,
                                       bool dependent);
    AnalysisResult clang_bit_int_type(SyntaxRef n, bool is_unsigned,
                                      QualifiedType &type);
    /* [ext:gnu_typeof] the type typeof ( expression or type-id ) denotes */
    AnalysisResult gnu_typeof_type(SyntaxRef n, QualifiedType &type);
    AnalysisResult clang_ext_vector_count(SyntaxRef at, SyntaxElement count,
                                          GnuAttributeSet &g);
    AnalysisResult clang_ext_vector_type(SyntaxRef at, const GnuAttributeSet &g,
                                         QualifiedType &type);
    AnalysisResult clang_ext_vector_attribute(SyntaxElement c,
                                              GnuAttributeSet &g, bool &is);
    uint64_t vector_layout(const Type &record, bool alignment) const;
    uint64_t ext_vector_layout(const Type &record, bool alignment) const;
    /* [ext:clang_matrix_type] */
    AnalysisResult clang_matrix_dimension(SyntaxRef at, SyntaxElement count,
                                          uint32_t &dimension,
                                          Optional<sema::Declared> &parameter);
    AnalysisResult clang_matrix_dimensions(SyntaxRef at, SyntaxElement first,
                                           SyntaxElement second,
                                           GnuAttributeSet &g);
    AnalysisResult clang_matrix_type(SyntaxRef at, const GnuAttributeSet &g,
                                     QualifiedType &type);
    uint64_t matrix_layout(const Type &record, bool alignment) const;
    AnalysisResult matrix_subscript(SyntaxRef n, bool row_allowed,
                                    ExpressionMeaning &base,
                                    ExpressionMeaning &index,
                                    ExpressionMeaning &m);
    AnalysisResult matrix_arithmetic(SyntaxRef n, PreprocessingOpOrPunc op,
                                     ExpressionMeaning &left,
                                     ExpressionMeaning &right,
                                     ExpressionMeaning &m);
    uint64_t bit_int_layout(uint64_t width, bool alignment) const;
    Optional<sema::DependentEntity> value_parameter_named(SyntaxElement e);
    Optional<sema::DependentEntity> value_parameter_in(SyntaxElement e);
    /* ... and the first entity it names that makes it value-dependent */
    Optional<sema::DependentEntity> dependent_entity_in(SyntaxElement e);
    Optional<sema::DependentEntity> dependent_entity_named(TokenIndex t,
                                                           TokenIndex first);
    /* the structure of sizeof or alignof of a type template-parameter (0 if
       n is no such expression) */
    uint32_t size_of_parameter_structure(SyntaxRef n);
    /* [temp.over.link]/5: an expression's structure, hash-consed (equal
       structures are one index, never 0): expression_nodes[index] */
    struct StructureNode {
        uint64_t word;
        uint32_t tag, a, b;
    };
    OwnedArray<StructureNode> expression_nodes;
    OwnedArray<uint32_t> expression_node_slots;
    uint32_t expression_node_make(uint32_t tag, uint64_t word, uint32_t a,
                                  uint32_t b);
    uint32_t expression_structure(SyntaxElement e);
    /* full_expression: x is one, whose temporaries' destructors it invokes
       ([except.spec]/6.2) */
    bool defaulted_member_throws(QualifiedType t);
    AnalysisResult potentially_throwing(SyntaxRef n, SemanticIndex x,
                                        bool &throwing,
                                        bool full_expression = false);
    bool temporary_destructor_throws(SemanticIndex x);
    AnalysisResult conditional_void_operand(SyntaxRef n,
                                            const ExpressionMeaning &c,
                                            const ExpressionMeaning &e2,
                                            const ExpressionMeaning &e3,
                                            ExpressionMeaning &m);
    AnalysisResult conditional_conversion(SyntaxRef n,
                                          const ExpressionMeaning &from,
                                          const ExpressionMeaning &to,
                                          bool apply, bool &possible,
                                          ExpressionMeaning &converted);
    AnalysisResult conditional_class_operands(SyntaxRef n,
                                              ExpressionMeaning &e2,
                                              ExpressionMeaning &e3);
    AnalysisResult glvalue_as(SyntaxRef n, ExpressionMeaning &m,
                              QualifiedType target);
    AnalysisResult conditional_operands(SyntaxRef n, const ExpressionMeaning &c,
                                        ExpressionMeaning e2,
                                        ExpressionMeaning e3,
                                        ExpressionMeaning &m);
    /* [expr.ass] */
    AnalysisResult assignment(SyntaxRef n, ExpressionMeaning &m);
    /* x = {...} of a class with a declared copy assignment operator */
    AnalysisResult braced_assignment(SyntaxRef n, PreprocessingOpOrPunc op,
                                     ExpressionMeaning &left,
                                     ExpressionMeaning &m);
    AnalysisResult
    assignment_of(SyntaxRef n, TokenIndex at, PreprocessingOpOrPunc op,
                  SyntaxElement left_syntax, SyntaxElement right_syntax,
                  ExpressionMeaning &left, ExpressionMeaning &right,
                  ExpressionMeaning &m);
    /* [meta.unary.prop] is_assignable, is_nothrow_assignable,
       is_trivially_assignable (ext/clang/assignable-traits.cpp) */
    AnalysisResult clang_assignable_trait(SyntaxRef n, int which,
                                          ExpressionMeaning &m);
    /* ( type-id , type-id ): __reference_binds_to_temporary and its
       constructs and converts forms (which 0, 1: direct-initialization, 2:
       copy-initialization) */
    AnalysisResult clang_reference_temporary_trait(SyntaxRef n, int which,
                                                   ExpressionMeaning &m);
    /* [expr.ass]/4: = of a class */
    AnalysisResult class_assignment(SyntaxRef n, PreprocessingOpOrPunc op,
                                    ExpressionMeaning &left,
                                    ExpressionMeaning &right,
                                    ExpressionMeaning &m);
    /* [expr.static.cast], [expr.const.cast], [expr.reinterpret.cast] */
    AnalysisResult dynamic_cast_to_reference(SyntaxRef n, QualifiedType to,
                                             ExpressionMeaning &m);
    /* [expr.typeid] */
    AnalysisResult type_identification(PostfixOperationTypeidOperation syntax,
                                       ExpressionMeaning &m);
    AnalysisResult named_cast(PostfixOperationNamedCast cast,
                              ExpressionMeaning &m);
    /* [expr.comma] */
    AnalysisResult comma(SyntaxRef n, ExpressionMeaning &m);
    /* a type-id ([dcl.name]) */
    Analysed<QualifiedType>
    type_id(TypeId n, Optional<uint32_t &> typedef_alignment = {});
    /* a type trait's type-id, which may be a variable length array */
    Analysed<QualifiedType> trait_type_id(TypeId n);
    AnalysisResult alignment_specifier(AlignmentSpecifier n,
                                       uint64_t &alignment);
    SyntaxElement class_head_name(SyntaxRef head) const;

    /* ---- standard conversions ([conv]) ---- */
    /* the fundamental type of t, none if t is no fundamental type */
    FundamentalType fundamental_of(QualifiedType t) const;
    /* [impl.clang] whether t is a va_list: __builtin_va_list itself
       (AAPCS64's struct), or on x86-64 System V the array of one
       __va_list_tag or the pointer to it a parameter or an argument is;
       cv is the cv-qualification of what the va_list designates (the
       object, the array's element or the pointee) */
    bool is_va_list(QualifiedType t, Qualifiers &cv) const;
    bool is_integral(QualifiedType t) const;
    bool is_floating(QualifiedType t) const;
    bool is_arithmetic(QualifiedType t) const;
    bool repeated_base_class(sema::Class c) const;
    bool substituted_void(SyntaxRef n);
    bool parenthesized_array_type_id(SyntaxElement n, QualifiedType &type,
                                     SyntaxElement &bound, AnalysisResult &r);
    bool is_pointer(QualifiedType t) const;
    /* [conv.qual]/3: the cv-combined type of pointers to pointers */
    bool composite_multilevel(QualifiedType x, QualifiedType y,
                              QualifiedType &composite);
    /* ... and of pointers to members, whose classes may differ at each
       level by derivation: Similarity::No when the types are not similar
       so, Unknown when that is not known */
    enum class Similarity : uint8_t { Yes, No, Unknown };
    Similarity cv_combined_levels(QualifiedType x, QualifiedType y,
                                  QualifiedType &composite);
    bool is_object_pointer(QualifiedType t) const;
    /* [conv.ptr]/1, [conv.mem]/1: the null pointer constant m to the null
       (member) pointer value of type to, by conversion kind */
    void null_pointer_constant_to(ExpressionMeaning &m, QualifiedType to,
                                  ConversionKind kind);
    /* [dcl.mptr]: a pointer to member; to a member function */
    bool is_member_pointer(QualifiedType t) const;
    bool is_member_function_pointer(QualifiedType t) const;
    /* [conv.mem]: m, a null pointer constant or a pointer to member, to
       the pointer-to-member type to (handled: to is one) */
    AnalysisResult member_pointer_conversion(SyntaxRef at, ExpressionMeaning &m,
                                             QualifiedType to, bool &handled);
    /* [conv.mem]/2 (to_base false), [expr.static.cast]/12 (to_base): the
       pointer to member m between class derived and its base on their
       non-virtual path, to type type; access checked if access */
    AnalysisResult member_pointer_along_path(TokenIndex at, sema::Class derived,
                                             sema::Class base,
                                             QualifiedType type, bool to_base,
                                             bool access, ExpressionMeaning &m);
    /* [expr.mptr.oper]: E1.*E2 (arrow false) and E1->*E2, the operands
       analysed */
    AnalysisResult member_pointer_operator(SyntaxRef n, TokenIndex at,
                                           bool arrow, ExpressionMeaning &left,
                                           ExpressionMeaning &right,
                                           ExpressionMeaning &m);
    /* [basic.lval]/6: the lvalue-to-rvalue, array-to-pointer and
       function-to-pointer conversions of an operand that is to be a
       prvalue */
    AnalysisResult operand_value(SyntaxRef at, ExpressionMeaning &m);
    AnalysisResult ellipsis_argument(SyntaxRef n, ExpressionMeaning &e,
                                     Optional<sema::Function> called);
    /* [conv.prom] */
    void promote(ExpressionMeaning &m);
    /* the type the integral prvalue m promotes to (its own type when no
       integral promotion applies, [conv.prom]/5 for a bit-field), and the
       type an integral type promotes to */
    FundamentalType integral_promotion(const ExpressionMeaning &m) const;
    FundamentalType promotion_of(FundamentalType t) const;
    /* a prvalue of enumeration type as its underlying type
       ([dcl.enum]/8: "the values of the enumeration are the values of the
       underlying type"): false if it has no enumeration type */
    bool enumeration_as_underlying(ExpressionMeaning &m);
    /* [conv.prom]/4-5: a prvalue of unscoped enumeration type promoted
       to an integer type; false if it has no unscoped enumeration type */
    bool promote_enumeration(ExpressionMeaning &m);
    /* the operands of a binary operator that takes arithmetic or
       unscoped enumeration operands: both promoted, or, both of one
       scoped enumeration type and comparison, both as its underlying
       type ([expr.arith.conv]/1.1) */
    void enumeration_operands(ExpressionMeaning &a, ExpressionMeaning &b,
                              bool comparison);
    /* a prvalue converted to the arithmetic type to, its value with it */
    void convert_arithmetic(ExpressionMeaning &m, FundamentalType to);
    bool constant_representable(const ExpressionMeaning &m, FundamentalType to,
                                bool &exact) const;
    /* ... its type and value, without the node */
    void arithmetic_value(ExpressionMeaning &m, FundamentalType to);
    /* [expr.arith.conv]: the operands' common type, both converted */
    FundamentalType usual_arithmetic_conversions(ExpressionMeaning &a,
                                                 ExpressionMeaning &b);
    /* [expr.const.cast]/7: whether a cast between pointers casts away
       constness at some level; *unknown: levels it does not decompose */
    bool casts_away_constness(QualifiedType from, QualifiedType to,
                              bool *unknown) const;
    /* [conv.qual]/2 */
    bool similar(QualifiedType a, QualifiedType b) const;
    /* [conv.qual]/3: whether a prvalue of type from converts to type to by
       a qualification conversion */
    void member_pointer_qualification(ExpressionMeaning &m, QualifiedType to);
    bool same_pointer_level(const struct Type &x, const struct Type &y) const;
    bool qualification_convertible(QualifiedType from, QualifiedType to) const;
    /* [conv.fctptr]/1: whether a prvalue of type from (pointer to noexcept
       function) converts to type to (pointer to function) */
    bool noexcept_function_pair(QualifiedType a, QualifiedType b) const;
    bool member_function_pointer_convertible(QualifiedType from,
                                             QualifiedType to) const;
    bool function_pointer_convertible(QualifiedType from,
                                      QualifiedType to) const;
    /* whether the function types a and b differ in their exception
       specification only */
    bool differ_in_exceptions(QualifiedType a, QualifiedType b) const;
    /* [class.temporary]/4: whether m is a prvalue of a class with a
       destructor, whose temporary a discarded-value expression would have
       to destroy (not analysed) */
    bool destroyed_temporary(const ExpressionMeaning &m) const;
    /* [dcl.init]/17.9: the standard conversion sequence of an implicit
       conversion of the prvalue m to to (cv-unqualified); ill-formed
       without one */
    AnalysisResult implicit_conversion(SyntaxRef at, ExpressionMeaning &m,
                                       QualifiedType to, bool direct);
    /* [conv.bool], [expr.context]/1: contextually converted to bool */
    AnalysisResult contextual_bool(SyntaxRef at, ExpressionMeaning &m);

    /* ---- constant expressions ([expr.const], constant-expression.cpp) ----
       What every construct that requires a constant expression asks,
       after operand_value: whether m is one (constant), with its value in
       m as an expression_meaning keeps it.  Unsupported when analysis
       cannot tell. */
    /* [expr.const]/11 */
    /* [expr.const]: the verdict on an expression constant_expression found
       not constant where a constant expression is required: ill-formed
       when the evaluator named the rule, else unsupported */
    AnalysisResult not_a_constant_expression(SyntaxRef at);
    AnalysisResult constant_expression(SyntaxRef at, ExpressionMeaning &m,
                                       bool &constant);
    /* [expr.const]/8 */
    AnalysisResult integral_constant_expression(SyntaxRef at,
                                                ExpressionMeaning &m,
                                                bool &constant);
    /* [expr.const]/8: the integral constant expression the syntax init is:
       its operand (a class type's by the conversion function of
       [stmt.switch]/2's contextual conversion), checked, its value */
    Analysed<IntegralConstant> integral_constant_expression(SyntaxRef at,
                                                            SyntaxElement init);
    /* [expr.const]/10: the same with a fixed type to (a class type's
       operand by the conversion function [over.match.conv] chooses for
       it); the value is converted, narrowing checked, by the caller that
       knows the type's enumeration */
    Analysed<IntegralConstant>
    converted_constant_expression(SyntaxRef at, SyntaxElement init,
                                  FundamentalType to);
    /* ... their operand: the class conversion, the type, the value */
    Analysed<IntegralConstant>
    integral_constant_operand(SyntaxRef at, SyntaxElement init,
                              Optional<FundamentalType> to);
    /* [expr.const]/10, of the integer type to: m converted to it */
    AnalysisResult converted_constant_expression(SyntaxRef at,
                                                 ExpressionMeaning &m,
                                                 FundamentalType to,
                                                 bool &constant);
    /* [expr.const]/10: a contextually converted constant expression of
       type bool, from the expression e */
    /* set by the evaluator when it answered "not constant" for a call of a
       specialization whose definition is ill-formed ([temp.inst]/1): an
       error there is not a substitution failure ([temp.deduct]/8), which
       the caller that drops a candidate for one does not tell apart */
    bool invalid_specialization_called = false;
    /* gnu_attribute_specifier reads abi_tag only: a class template's head
       names its specializations before the other attributes' arguments
       can be analysed */
    bool reading_abi_tag_only = false;
    AnalysisResult bool_constant_expression(SyntaxRef at, SyntaxElement e,
                                            bool &constant, bool &value);
    /* [except.spec]/2: whether the noexcept-specifier n makes the exception
       specification non-throwing */
    AnalysisResult noexcept_specifier(NoexceptSpecifier n, bool member,
                                      bool &non_throwing);
    /* ... with the function_parameters in scope ([basic.scope.param]) */
    void open_parameter_scope();
    /* ... the parameters of the list, a function declarator's own not yet
       finished: what a later parameter's declaration finds
       ([basic.scope.pdecl]/1) */
    void open_parameter_scope(const OwnedArray<ParameterMeaning> &list,
                              uint32_t empty_pack);
    /* whether the declaration n names one of the parameters of the list */
    bool names_earlier_parameter(SyntaxRef n,
                                 const OwnedArray<ParameterMeaning> &list);
    AnalysisResult dynamic_exception_types(SyntaxRef n, bool member,
                                           OwnedArray<uint32_t> &types);
    AnalysisResult dynamic_exception_type(SyntaxElement c, bool member,
                                          QualifiedType type,
                                          OwnedArray<uint32_t> &types);
    ExceptionSpecification dynamic_exception_value(SyntaxRef n,
                                                   OwnedArray<uint32_t> &types);
    ExceptionSpecification
    resolved_exceptions(ExceptionSpecification exceptions, QualifiedType type,
                        GnuFlags gnu_flags) const;
    /* [except.spec]/5 of C++14: 1 when f's exception specification
       allows no exception that overridden's does not, 0 when it allows
       more, -1 when that is not known */
    /* [except.spec]/5 of C++14: a pointer to function initialized or
       assigned from the function the semantic node `node` names */
    AnalysisResult pointer_exceptions_superset(SyntaxRef at,
                                               ExceptionSpecification target,
                                               SemanticIndex node);
    int exceptions_no_laxer(ExceptionSpecification f,
                            ExceptionSpecification overridden);
    int exception_type_allowed(TypeIndex t, ExceptionSpecification list);
    bool same_exceptions(ExceptionSpecification a,
                         ExceptionSpecification b) const;
    void bind_guide_member_types(SyntaxRef definition, sema::Scope scope);
    /* value_dependent: n's own, not a declaration's that analysing n
       needed (dependent_exception_specifications grows with both) */
    AnalysisResult parameter_scope_noexcept(SyntaxRef n, bool member,
                                            bool &non_throwing,
                                            bool &value_dependent);
    /* the noexcept-specifier of the member function declarator analysed last
       that waits for its class's closing } ([class.mem]/6), or 0 */
    SyntaxRef deferred_noexcept;
    /* implicit_guide_type's declarator: no exception specification */
    bool forming_guide_type = false;
    struct PendingNoexcept {
        sema::Function function;
        SyntaxRef specifier = 0;
        /* the declarator's parameters, which the specifier may name: a
           range of pending_noexcept_parameters */
        size_t first_parameter = 0, parameter_count = 0;
        /* the declarator's cv-qualifier-seq: this's pointee in the specifier
           ([expr.prim.this]/2) */
        Qualifiers cv = cv_none;
    };
    OwnedArray<PendingNoexcept> pending_noexcepts;
    /* never shrunk: an instantiation inside member_noexcept_specifiers
       finishes another class, whose own run must leave the ranges of the
       outer pending entries valid */
    OwnedArray<ParameterMeaning> pending_noexcept_parameters;
    size_t deferred_first_parameter = 0, deferred_parameter_count = 0;
    bool templated_class(sema::Class c) const;
    bool namespace_scope_class(sema::Scope c) const;
    AnalysisResult untemplated_requires_clause(SyntaxRef n, sema::Class c,
                                               const char *what);
    bool noexcept_needs_complete_class(SyntaxRef n);
    /* whether a noexcept-specifier in the tokens [first, end) of class
       template C (name) asks noexcept of the template specialized with
       itself, C<C>: a specification that needs another, without end */
    bool noexcept_needs_itself(TokenIndex first, TokenIndex end,
                               uint32_t name) const;
    bool names_parameter_of_class(SyntaxRef n, sema::Class c);
    AnalysisResult member_noexcept_specifiers(sema::Class c);
    /* whether the class of t has no size and cannot get one before its
       own definition ends: a class being defined, or a specialization one
       of whose type arguments is (a pair<int, J> inside J) */
    bool awaits_definition(QualifiedType t, unsigned depth = 0) const;
    /* [expr.const]/5: the evaluation of the semantic tree node as a core
       constant expression (expression/constant-evaluation.cpp): well_formed
       with its value in v and constant true; constant false if it is not one;
       unsupported where the evaluator has no rules yet */
    /* evaluate_constant's evaluation is the whole constant expression:
       storage it allocated and left is not a constant expression
       ([expr.const]/5.18) */
    bool whole_constant_expression = false;
    AnalysisResult evaluate_constant(SyntaxRef at, SemanticIndex node,
                                     ConstantValue &v, bool &constant);
    /* ... the evaluation alone: constant with the value in v, not_constant,
       or unknown (no refusal recorded) */
    Constness evaluate_value(SemanticIndex node, ConstantValue &v,
                             bool manifestly_constant_evaluated = true,
                             bool refold = false);
    /* ... of an expression of type void (an immediate invocation for its
       effects): constant, not_constant or unknown */
    Constness evaluate_effects(SemanticIndex node);
    void fold_reinterpreted_integer(ExpressionMeaning &m, bool &constant);
    /* [expr.const]/4: whether a reference's initializer (a binding) designates
       an object of static storage duration, a core constant expression */
    Constness
    evaluate_reference_binding(SemanticIndex node, bool automatic = false,
                               Optional<sema::Variable> variable_handle = {});
    /* whether the last evaluation's not_constant was a rule of [expr.const]/5
       that clang applies as it is */
    bool evaluation_rule_applied() const;
    /* ... and its message (clang's note), or null */
    const char *evaluation_rule_note() const;
    /* the last not_constant answer was the read of a member of a union
       that is not the active one ([class.union]/2, [expr.const]/5.9) */
    bool evaluation_read_inactive_member() const;
    bool evaluation_modified_outside_object() const;
    /* whether the evaluator finds a rule of [expr.const]/5 clang applies as
       it is in a node the analysis folded as not constant (the fold's own
       answer is not taken) */
    bool refuted_by_rule(SemanticIndex node);
    /* the read of a variable not usable in constant expressions: not_constant
       with its rule, or unknown */
    Constness unusable_variable_read(const Entity &e, bool potential) const;
    /* one evaluation's state: the objects of the evaluation (locals and
       parameters of the constexpr functions it calls, [expr.const]/5.8:
       their lifetime began within it), the depth of invocations and the
       full-expressions evaluated, against [implimits] */
    struct ConstantEvaluation {
        /* a node to evaluate as though the analysis had not folded it */
        SemanticIndex unfolded;
        /* a value-initialized object's subobjects were zero-initialized
           first ([dcl.init]/8.2): a constructor of one an implicit
           constructor runs keeps those zeros */
        bool zeroed = false;
        /* a conversion of a scalar to a vector is evaluated, its value
           the lanes' (splat_call_value) */
        bool splats = false;
        /* [class.cdtor]/4: the objects whose constructor or destructor is
           running, innermost last, and whether its virtual table pointer
           is stored (after the bases are initialized): a virtual call on
           one (or a base of it) calls the final overrider in that class,
           before the store the one in the base's */
        struct Construction {
            uint32_t place = 0;
            bool typed = false;
        };
        OwnedArray<Construction> constructing;
        /* [dcl.fct.default]/5: the call whose default argument is
           evaluated, for the source_location builtins in it */
        TokenIndex call_site_at;
        /* a placement new's initialization of storage that held an object:
           its subobjects keep their places ([basic.life]/8) */
        bool reusing_storage = false;
        Optional<sema::Declared> call_site_function;
        /* [ext:clang_vla] clang's folding of a bound that is no constant
           expression: a null pointer converted to an integer is 0
           (fold_constant) */
        bool folding = false;
        /* the variables whose initializers a fold is reading: one read
           again from its own initializer is not folded (a = b, b = a) */
        OwnedArray<sema::Declared> folding_reads;
        /* [impl.clang] the folding of an enable_if or diagnose_if
           condition: a const variable is read as a constexpr one */
        bool reads_const = false;
        /* the elements of the arrays in objects (an element's value may be
           an array whose elements are further on), and whether each may
           not be modified: an element of a variable whose lifetime did not
           begin within the evaluation ([expr.const]/5.16) */
        OwnedArray<ConstantValue> elements;
        OwnedArray<uint8_t> element_read_only;
        struct Object {
            Optional<sema::Declared> entity;
            /* frame 0: a variable of static storage duration read */
            uint32_t frame = 0;
            bool read_only = false;
            /* a parameter whose value the check of a body for a potential
               constant expression does not know: a read of it is unknown */
            bool opaque = false;
            /* a variable of static storage duration that is not usable in
               constant expressions: its address is known, reading it is
               not constant ([expr.const]/5.8) */
            bool unusable = false;
            /* made by a new-expression; deleted ([expr.new], [expr.delete]) */
            bool heap = false, freed = false;
            /* [expr.const]/5.18, [allocator.members]: storage a call of
               the global allocation function made, this many bytes, with
               no type yet: the cast of its pointer to T* ([expr.static.cast]
               /13) makes it an array of T (value, none per element until
               a construct_at starts its lifetime) */
            uint64_t raw_bytes = 0;
            bool raw = false;
            /* its number among the evaluation's objects: unlike its
               place, never reused */
            uint32_t serial = 0;
            /* a string literal's array */
            bool literal = false;
            /* [ext:clang_source_location] __builtin_source_location()'s
               object, of static storage: no data the lowering has */
            bool source_location = false;
            /* ... or an object whose lifetime began outside the evaluation
               and is not usable in it ([expr.const]/5.8, /5.16): designated
               (its address is a constant), a read or a write is not a
               constant expression */
            bool outside = false;
            /* ... the object a reference of unknown origin designates
               ([expr.const]/5.12 after P2280R4), entity the reference: of
               its referenced type, its dynamic type not known */
            bool unknown_referent = false;
            /* ... a variable of static storage duration that is not
               usable in constant expressions ([expr.const]/4) */
            bool static_unusable = false;
            /* ... a member of such an object, designated only (its
               address is a constant, [expr.const]/13): no value */
            bool static_part = false;
            /* an inactive union member (or subobject thereof), designated
               without reading or writing ([expr.const]/5.9) */
            bool inactive_union = false;
            /* a temporary a reference binding materialized
               ([class.temporary]/2), of const-qualified type or not; the
               latter, extended by a variable and read from another
               evaluation, is designated only ([expr.const]/4, /5.8) */
            bool temporary = false, const_temporary = false,
                 mutable_temporary = false;
            /* ... one a reference variable of static storage duration
               extends: of static storage duration too ([class.temporary]/6),
               its address a permitted result ([expr.const]/13), the tree
               below &r */
            bool extended_static = false;
            /* ... and the pointer to it as an expression (the analysis's
               tree of its address), or 0 when none is known */
            SemanticIndex tree;
            /* ... of this object, as this member or base: the same
               designation is the same object ([expr.eq]) */
            uint32_t part_of = 0;
            /* an entity number, or opaque_element_key + an element's offset */
            uint32_t part_key = 0;
            bool heap_array = false;
            QualifiedType allocated_type;
            ConstantValue value;
        };
        OwnedArray<Object> objects;
        /* the objects whose destructor runs when their scope ends, last
           made last: the index of the object, its declared type */
        struct Destruction {
            uint32_t object = 0;
            QualifiedType type;
        };
        OwnedArray<Destruction> destructions;
        /* inside a statement that ends its full-expressions: a temporary
           with a destructor may be made */
        uint32_t temporaries_ok = 0;
        /* a speculative evaluation's floor: the objects and elements below
           it, made before, are not modified (place_unmodifiable) */
        uint32_t speculative_objects = 0, speculative_elements = 0;
        /* the new-expressions' objects not deleted yet, and the object
           the allocated nodes being evaluated stand for (the innermost
           last) */
        uint32_t heap_live = 0;
        /* the array allocations delete[] ended: an element pointer into one
           is checked only while there are any */
        uint32_t freed_heap_arrays = 0;
        OwnedArray<uint32_t> allocations;
        /* the indexes of the enclosing array_loops, innermost last */
        OwnedArray<uint64_t> array_indexes;
        /* evaluate_object for a store (an assignment's target, an object
           constructed in place) or for a read: a union's member that is
           not active is made so, or is not constant */
        uint32_t writing = 0, reading = 0;
        /* the variable whose own initializer is evaluated: a member of it
           is read as that evaluation goes on */
        Optional<sema::Declared> initialized_variable;
        /* evaluate_object for the object expression of a member call */
        bool member_call_object = false;
        /* a node whose object was evaluated already (E1 of E1.*E2, before
           E2, [expr.mptr.oper]/4): evaluate_object answers it with
           evaluated_object once */
        SemanticIndex evaluated_node;
        uint32_t evaluated_object = 0;
        /* for the next evaluate_invocation: an assignment operator's call
           in operator notation ([expr.ass]/1, [over.match.oper]/2: the
           right operand first): the arguments in reverse, or the object
           expression (this node) after the argument */
        bool reversed_operands = false;
        SemanticIndex deferred_self;
        /* the object the last increment or decrement evaluated wrote */
        uint32_t incremented = 0;
        /* [basic.life]/1, [expr.const]/5.8: the places whose initialization
           (a constructor's store of a member) is under way: an assignment
           to one from its own initializer is outside its lifetime */
        static constexpr uint32_t initializing_limit = 8;
        uint32_t initializing[initializing_limit] = {};
        uint32_t initializing_count = 0;
        /* an object expression evaluated and not read ([expr.ref]/6.1): an
           inactive union member is designated without being read */
        uint32_t designating = 0;
        /* the string literals evaluated, one object each, which stay for
           the whole evaluation: what lies below them stays too */
        struct LiteralObject {
            TokenIndex at = 0;
            uint32_t object = 0;
        };
        OwnedArray<LiteralObject> literals;
        /* drop the objects from `count` on, and their literals' entries */
        void truncate_objects(size_t count)
        {
            objects.resize(count);
            size_t kept = literals.size();
            while (kept && literals[kept - 1].object >= count)
                kept--;
            literals.resize(kept);
        }
        /* the token of the string literal object `object` is, or none: the
           literals are in their objects' order */
        TokenIndex literal_token(uint32_t object) const
        {
            size_t low = 0, high = literals.size();
            while (low < high) {
                const size_t middle = low + (high - low) / 2;
                if (literals[middle].object <= object)
                    low = middle + 1;
                else
                    high = middle;
            }
            if (low && literals[low - 1].object == object)
                return literals[low - 1].at;
            return {};
        }
        /* the highest token among them: a later one is a new literal (a
           table of strings is otherwise quadratic) */
        TokenIndex last_literal_at;
        /* where pointer_tree found the last array: a table's pointers go
           to arrays made one after the other */
        mutable size_t array_cursor = 0;
        /* the elements of the local constexpr arrays, for the result's
           check (permitted_result), gathered once */
        struct ElementRun {
            uint32_t first = 0, count = 0;
        };
        mutable OwnedArray<ElementRun> local_arrays;
        mutable bool local_arrays_gathered = false;
        uint32_t object_floor = 0, element_floor = 0;
        uint32_t serials = 0;
        uint32_t depth = 0;
        uint32_t full_expressions = 0;
        /* the function whose body is being evaluated (0: none) */
        Optional<sema::Function> function;
        /* the frame of the invocation being evaluated (0: none) and the
           frames numbered so far */
        uint32_t frame = 0, frames = 0;
        /* a break or continue statement being executed ([stmt.jump]) */
        uint8_t jump = 0;
        /* a switch statement's jump to this case or default label
           ([stmt.switch]/5): the statements before it are passed over */
        SemanticIndex seek;
        /* potential_constant's evaluation: an unknown operand does not stop
           the evaluation of the operands beside it, nor an unknown
           condition that of both arms of a conditional */
        bool potential = false;
        /* evaluate_analysed_expressions' evaluation of any expression,
           which need not be manifestly constant-evaluated
           ([expr.const]/14): __builtin_is_constant_evaluated is unknown */
        bool any_expression = false;
        /* an expression that is not manifestly constant-evaluated
           ([expr.const]/14) but which the front end folds as clang does (an
           if condition): __builtin_is_constant_evaluated is false
           ([meta.const.eval]/1) */
        bool not_manifest = false;
        /* for the claims (evaluate_analysed_expressions): a function whose
           body begins after this token is not defined yet where the claim
           is placed ([expr.const]/5.3); 0: every body counts */
        TokenIndex defined_before = 0;
    };
    /* The evaluator's parts (expression/constant-evaluation.cpp).  Each answers
       constant (with the value), not_constant (not a core constant
       expression), or unknown where the evaluator has no rules (analysis's
       unsupported [expr.const]).  evaluate_object: the object a glvalue
       designates among state.objects; evaluate_read: the value a glvalue's
       lvalue-to-rvalue conversion reads; evaluate_statement: returned is set
       by a return statement, with its value in result */
    /* the evaluation of an object of type t initialized by init, which is
       state.objects[0] ([temp.arg.nontype]/2's converted argument of class
       type) */
    Constness evaluate_object_initializer(ConstantEvaluation &state,
                                          QualifiedType t, SemanticIndex init);
    /* the object a destructor runs on at the end of its scope: the last one
       made, or the one given (a variable's initialization may make others,
       a temporary a constructor's argument stays in) */
    static constexpr uint32_t last_object = ~0u;
    void add_destroyed(ConstantEvaluation &state, QualifiedType type,
                       uint32_t object = last_object);
    Constness destroy_object(ConstantEvaluation &state, uint32_t place,
                             QualifiedType type);
    Constness end_full_expression(ConstantEvaluation &state, size_t keep,
                                  Constness c, ConstantValue &result);
    Constness leave_scope(ConstantEvaluation &state, size_t objects,
                          size_t elements, bool &returned,
                          ConstantValue &result, Constness c);
    Constness
    evaluate_union_initialization(ConstantEvaluation &state, SemanticIndex init,
                                  bool zero, uint32_t given, NodeList items,
                                  bool read_only, uint32_t place,
                                  Optional<sema::Class> c_entity_class);
    void assign_value(ConstantEvaluation &state, uint32_t place,
                      const ConstantValue &v);
    bool opaque_element_place(ConstantEvaluation &state, SemanticIndex node,
                              const ConstantValue &p, uint32_t &object);
    bool designate_static_part(ConstantEvaluation &state, uint32_t whole,
                               uint32_t &part, SemanticIndex tree,
                               uint32_t key);
    Constness base_subobject_place(ConstantEvaluation &state, uint32_t place,
                                   Optional<sema::Field> base_field,
                                   uint32_t &out, QualifiedType pointer_type,
                                   TokenIndex at);
    bool find_base_subobject(ConstantEvaluation &state, uint32_t place,
                             sema::Field base, uint32_t &out);
    Constness derived_object_place(const ConstantEvaluation &state,
                                   uint32_t place,
                                   Optional<sema::Field> base_field,
                                   uint32_t &out) const;
    bool has_indeterminate_member(const ConstantEvaluation &state,
                                  const ConstantValue &v) const;
    uint32_t empty_base_target(ConstantEvaluation &state, QualifiedType t,
                               uint32_t place);
    bool initialized_static_object(const ConstantEvaluation &state,
                                   uint32_t place) const;
    bool empty_base_of_initialized_variable(const ConstantEvaluation &state,
                                            uint32_t place,
                                            Optional<sema::Field> base) const;
    SemanticIndex empty_base_pointer_tree(QualifiedType t,
                                          sema::Variable variable,
                                          SemanticIndex variable_node,
                                          TokenIndex at);
    Constness downcast_static_base(ConstantEvaluation &state, uint32_t place,
                                   sema::Field base, ConstantValue &v,
                                   QualifiedType pointer_type, TokenIndex at);
    Constness convert_base_pointer(ConstantEvaluation &state, bool to_base,
                                   sema::Field base, const ConstantValue &p,
                                   ConstantValue &v, QualifiedType pointer_type,
                                   TokenIndex at);
    Constness evaluate_subscript_pointer(ConstantEvaluation &state,
                                         SemanticIndex node,
                                         ConstantValue &moved);
    ConstantValue bit_field_stored(SemanticIndex target, ConstantValue v) const;
    ConstantValue bit_field_member_stored(sema::Field member,
                                          ConstantValue v) const;
    bool pointer_offset_count(QualifiedType type, const ConstantValue &i,
                              common::Int128 &n) const;
    void pin_objects(ConstantEvaluation &state) const;
    void locate_element_array(const ConstantEvaluation &state, uint32_t index,
                              ConstantValue &v) const;
    /* (constructed: or the innermost object under construction or
       destruction on the way, [class.cdtor]/4) */
    uint32_t most_derived_place(const ConstantEvaluation &state, uint32_t place,
                                bool constructed = false) const;
    bool subobject_of_class(const ConstantEvaluation &state, uint32_t place,
                            sema::Class target, uint32_t &out) const;
    Constness virtual_target(const ConstantEvaluation &state,
                             const ConstantValue &self, sema::Function f,
                             Optional<sema::Declared> &g,
                             ConstantValue &adjusted) const;
    SemanticIndex pointer_tree(const ConstantEvaluation &state, QualifiedType t,
                               const ConstantValue &v, TokenIndex at);
    SemanticIndex array_element_pointer(const ExpressionMeaning &m,
                                        SemanticIndex array, uint32_t index,
                                        TokenIndex at);
    SemanticIndex static_subobject_tree(const ConstantEvaluation &state,
                                        uint32_t element, uint32_t array_first,
                                        uint64_t array_count,
                                        QualifiedType &type, TokenIndex at);
    SemanticIndex subobject_tree(const ConstantEvaluation &state,
                                 const ConstantValue &whole, QualifiedType t,
                                 SemanticIndex object, uint32_t element,
                                 uint32_t array_first, uint64_t array_count,
                                 QualifiedType &type, TokenIndex at,
                                 uint32_t depth);
    bool immediate_function_address(const ConstantEvaluation &state,
                                    const ConstantValue &v) const;
    Constness permitted_result(const ConstantEvaluation &state,
                               const ConstantValue &v,
                               bool reference = false) const;
    ConstantValue vector_value(ConstantEvaluation &state,
                               const OwnedArray<ConstantValue> &values);
    Constness evaluate_vector_splat(ConstantEvaluation &state,
                                    const SemanticNode &x, ConstantValue &v);
    Constness evaluate_vector_cast(ConstantEvaluation &state,
                                   const SemanticNode &x, ConstantValue &v);
    Constness evaluate_vector_binary(ConstantEvaluation &state,
                                     const SemanticNode &x, ConstantValue &v);
    Constness evaluate_vector_unary(ConstantEvaluation &state,
                                    const SemanticNode &x, ConstantValue &v);
    Constness evaluate_vector_assignment(ConstantEvaluation &state,
                                         const SemanticNode &x,
                                         QualifiedType assigned,
                                         uint32_t target,
                                         const ConstantValue &y);
    Constness evaluate_vector_lanes(ConstantEvaluation &state,
                                    PreprocessingOpOrPunc op,
                                    const ConstantValue (&whole)[2],
                                    const bool (&vector)[2],
                                    const FundamentalType (&lane)[2],
                                    uint32_t count, FundamentalType out,
                                    ConstantValue &v);
    Constness evaluate_node(ConstantEvaluation &state, SemanticIndex node,
                            ConstantValue &v);
    bool null_based_address(ConstantEvaluation &state, SemanticIndex node,
                            uint64_t &offset, bool lvalue);
    /* [expr.const]/5.18: ::operator new(n) and ::operator delete(p) called
       in the evaluation (handled false: the call is some other) */
    Constness evaluate_allocation_call(ConstantEvaluation &state,
                                       sema::FunctionOrVariable called,
                                       const SemanticNode &call,
                                       ConstantValue &v, bool &handled);
    /* [expr.static.cast]/13: the cast of an allocation's pointer to T*:
       the storage becomes an array of T with no element alive */
    Constness cast_allocation(ConstantEvaluation &state, QualifiedType to,
                              ConstantValue &v);
    /* the heap object an allocation's array (or its raw storage) is, among
       the evaluation's objects: p's base, or ~0u */
    Constness placement_target(const ConstantEvaluation &state,
                               const ConstantValue &where,
                               SemanticIndex argument,
                               QualifiedType made) const;
    void mark_temporaries(ConstantEvaluation &state, size_t objects_before,
                          uint32_t object, QualifiedType referred) const;
    /* the array new-expression's object whose elements p points to the
       first of, ~0u if none */
    uint32_t heap_array_owner(const ConstantEvaluation &state,
                              const ConstantValue &p) const;
    uint32_t allocation_owner(const ConstantEvaluation &state,
                              const ConstantValue &p) const;
    Constness evaluate_memory_copy(ConstantEvaluation &state,
                                   const SemanticNode &call, ConstantValue &v);
    void array_element_pointer(const ConstantEvaluation &state, uint32_t place,
                               ConstantValue &p) const;
    Constness evaluate_statement(ConstantEvaluation &state, SemanticIndex node,
                                 bool &returned, ConstantValue &result);
    Constness evaluate_floating_builtin(ConstantEvaluation &state,
                                        sema::Function builtin,
                                        const SemanticNode &call,
                                        ConstantValue &v);
    Constness evaluate_query_builtin(ConstantEvaluation &state, int which,
                                     const SemanticNode &call,
                                     ConstantValue &v);
    Constness evaluate_bit_count(ConstantEvaluation &state, int which,
                                 const SemanticNode &call, ConstantValue &v);
    Constness evaluate_builtin_fold(ConstantEvaluation &state,
                                    const GnuBuiltin &b,
                                    const SemanticNode &call, ConstantValue &v);
    Constness evaluate_integer_builtin(ConstantEvaluation &state,
                                       const GnuBuiltin &b,
                                       const SemanticNode &call,
                                       ConstantValue &v);
    Constness evaluate_floating_classification(ConstantEvaluation &state,
                                               const GnuBuiltin &b,
                                               const SemanticNode &call,
                                               ConstantValue &v);
    Constness evaluate_string_builtin(ConstantEvaluation &state,
                                      const GnuBuiltin &b,
                                      const SemanticNode &call,
                                      ConstantValue &v);
    bool effect_free(SemanticIndex n) const;
    /* a value read in n that a write may change: an lvalue-to-rvalue
       conversion ([conv.lval]) of an object not const */
    bool reads_a_value(SemanticIndex n) const;
    Constness evaluate_object_size_builtin(ConstantEvaluation &state,
                                           const SemanticNode &call,
                                           bool dynamic, ConstantValue &v);
    Constness evaluate_carry_builtin(ConstantEvaluation &state,
                                     const GnuBuiltin &b,
                                     const SemanticNode &call,
                                     ConstantValue &v);
    Constness evaluate_overflow_builtin(ConstantEvaluation &state,
                                        const GnuBuiltin &b,
                                        const SemanticNode &call,
                                        ConstantValue &v);
    Constness evaluate_stdc_bits(ConstantEvaluation &state, int which,
                                 const SemanticNode &call, ConstantValue &v);
    Constness evaluate_align(ConstantEvaluation &state, int which,
                             const SemanticNode &call, ConstantValue &v);
    Constness evaluate_bswap(ConstantEvaluation &state,
                             const SemanticNode &call, ConstantValue &v);
    Constness evaluate_call(ConstantEvaluation &state, SemanticIndex node,
                            ConstantValue &v);
    /* [impl.clang] diagnose_if: whether the condition is a constant
       expression with the value true when the parameters have the values of
       the arguments (diagnose_if_call) */
    ConditionAnswer condition_with_arguments(
        SemanticIndex condition, const Optional<sema::Declared> *parameters,
        size_t parameter_count, const SemanticIndex *arguments);
    bool function_pointer_type(QualifiedType t) const;
    SemanticIndex reference_tree(const ConstantEvaluation &state,
                                 QualifiedType t, const ConstantValue &v,
                                 TokenIndex at);
    Constness evaluate_discarded(ConstantEvaluation &state, SemanticIndex node);
    bool discarded_indirection(ConstantEvaluation &state, SemanticIndex node,
                               Constness &c);
    Constness accessed_member(ConstantEvaluation &state, SemanticIndex node,
                              Optional<sema::Declared> &member);
    bool closure_this(const Entity &e) const;
    uint32_t unknown_referent_object(ConstantEvaluation &state,
                                     sema::Declared e);
    bool captured_reference_outside(const ConstantEvaluation &state,
                                    SemanticIndex node) const;
    uint64_t complete_object_of(const ConstantEvaluation &state,
                                const ConstantValue &p) const;
    Constness converted_member_class(Optional<sema::Class> target,
                                     sema::Class member_class) const;
    Constness complete_object_has_member(QualifiedType t,
                                         sema::Class target) const;
    Constness member_class_place(const ConstantEvaluation &state,
                                 uint32_t place, sema::FieldOrFunction member,
                                 uint32_t &out) const;
    bool object_of_variable(const ConstantEvaluation &state,
                            EntityIndex variable, uint32_t &object) const;
    Constness evaluate_object(ConstantEvaluation &state, SemanticIndex node,
                              uint32_t &object);
    Constness evaluate_read(ConstantEvaluation &state, SemanticIndex node,
                            ConstantValue &v);
    /* [dcl.init.ref]: a reference bound to the glvalue node: the pointer
       to its object */
    Constness evaluate_binding(ConstantEvaluation &state, SemanticIndex node,
                               ConstantValue &v);
    /* [conv.array]: the pointer to the first element of the array glvalue */
    Constness evaluate_array_pointer(ConstantEvaluation &state,
                                     SemanticIndex node, ConstantValue &v);
    Constness first_element_pointer(ConstantEvaluation &state, uint32_t array,
                                    ConstantValue &v);
    /* [lex.string]/9: a read-only char array object of text and its zero */
    uint32_t text_object(ConstantEvaluation &state, const char *text,
                         size_t size);
    Constness evaluate_source_location(ConstantEvaluation &state,
                                       const SemanticNode &x, ConstantValue &v);
    Constness source_location_object(ConstantEvaluation &state, TokenIndex at,
                                     Optional<sema::Function> function,
                                     QualifiedType pointer, ConstantValue &v);
    /* [expr.add]/4: p moved by n elements */
    Constness offset_pointer(const ConstantValue &p, common::Int128 n,
                             ConstantValue &moved) const;
    /* [expr.unary.op]/1: the place of the object p points to */
    Constness pointed_place(const ConstantEvaluation &state,
                            const ConstantValue &p, uint32_t &place) const;
    /* [expr.add], [expr.rel], [expr.eq]: a binary operator with a pointer
       operand */
    bool place_in_object(const ConstantEvaluation &state, uint32_t place,
                         uint32_t &root, uint64_t &offset) const;
    /* the one object or element whose value holds the element place */
    bool place_container(const ConstantEvaluation &state, uint32_t place,
                         uint32_t &parent, ConstantValue &held) const;
    /* [expr.dynamic.cast]/7, /9: the class object of which the place is a
       base class subobject, through base links only (a data member is a
       most derived object of its own) */
    bool base_link_parent(const ConstantEvaluation &state, uint32_t place,
                          uint32_t &parent) const;
    bool weak_address(const ConstantEvaluation &state,
                      const ConstantValue &pointer) const;
    bool declaration_well_formed(SyntaxRef node) const;
    Optional<sema::Variable> pointed_variable(const ConstantEvaluation &state,
                                              const ConstantValue &p,
                                              uint64_t &offset,
                                              uint64_t &step) const;
    SemanticIndex without_address_casts(SemanticIndex node) const;
    Constness evaluate_pointer_binary(ConstantEvaluation &state,
                                      SemanticIndex node, ConstantValue &v);
    /* [expr.rel]/4: the order of the places a and b, designated parts of
       one object of static storage duration (designate_static_part) */
    Constness static_part_order(const ConstantEvaluation &state, uint32_t a,
                                uint32_t b, bool relational, int &order);
    Constness evaluate_condition(ConstantEvaluation &state, SemanticIndex node,
                                 ConstantValue &v);
    Constness evaluate_own_initializer(ConstantEvaluation &state,
                                       const Entity &e, uint32_t object);
    /* the object of type t at place initialized by init (0: none, its
       value indeterminate), arrays and class objects with their elements
       in state.elements.  The evaluator's own values: a pointer is
       kind pointer with the place it points to in first (count 0: a null
       pointer); a class object is kind class_object, designator its
       class, its non-static data members' values in elements[first ..
       first + count) */
    Constness evaluate_initialization(ConstantEvaluation &state,
                                      QualifiedType t, SemanticIndex init,
                                      bool read_only, uint32_t place);
    /* the class of t when the evaluator models its objects: complete, no
       base classes, not a union (0: not) */
    Optional<sema::Class> evaluated_class(QualifiedType t) const;
    /* a copy of v whose elements (an array's, a class object's) are new */
    void retire_element(ConstantEvaluation &state, uint32_t element);
    uint32_t union_member_slot(sema::Class union_class,
                               sema::Field member) const;
    void activate_union_member(ConstantEvaluation &state, uint32_t place,
                               sema::Field member);
    ConstantValue copy_value(ConstantEvaluation &state, const ConstantValue &v,
                             bool read_only);
    /* [class.ctor]: the constructor call node initializes the object at
       place */
    Constness evaluate_construct(ConstantEvaluation &state, SemanticIndex node,
                                 uint32_t place);
    /* the invocation of function f (a pointer to the object for a
       non-static member function's this, or kind none), the arguments
       list[first .. first + count) */
    void analyse_postponed_body(sema::Function f);
    void require_destructor_definition(QualifiedType type);
    /* [impl.clang] before C++11, the classes whose implicit virtual
       destructor has no usual deallocation function: clang reports it when
       it defines the destructor, at the first use that needs it, and that
       use's declaration is rejected too */
    OwnedArray<sema::Class> implicit_destructor_errors;
    Constness evaluate_invocation(ConstantEvaluation &state,
                                  sema::Declared f_declared,
                                  const ConstantValue &self, uint32_t first,
                                  uint32_t count, bool &returned,
                                  ConstantValue &result);
    /* [dcl.constexpr]/10 for a constexpr variable of class type: whether
       its initialization init is a constant expression */
    /* [cmp.categories]: the category's ordering_category, computed at the
       first call */
    OwnedArray<OrderingCategory> ordering_categories;
    const OrderingCategory &ordering_values(sema::Class category);
    bool ordering_values_evaluated(sema::Class category, int8_t (&values)[4]);
    /* [expr.spaceship]/4-7: the category object of a built-in p <=> q */
    Constness evaluate_spaceship(ConstantEvaluation &state,
                                 const SemanticNode &x, FundamentalType t,
                                 const ConstantValue &p, const ConstantValue &q,
                                 ConstantValue &v);
    Constness evaluate_variable(QualifiedType t, SemanticIndex init,
                                TokenIndex at, SemanticIndex &value,
                                Optional<sema::Variable> variable_handle = {});
    /* the tree of constant and initializer_list nodes for an evaluated
       object of type t, which lowering emits as data (0: a value it cannot
       be, an indeterminate member, a pointer) */
    SemanticIndex value_tree(const ConstantEvaluation &state, QualifiedType t,
                             const ConstantValue &v, TokenIndex at);
    AnalysisResult thread_local_mismatch(SyntaxRef declaration);
    AnalysisResult dynamic_constinit(SyntaxRef declaration,
                                     sema::Variable variable = {});
    bool static_thread_local(Optional<sema::Variable> variable) const;
    AnalysisResult default_initialize_variable(SyntaxRef declaration,
                                               sema::Variable e,
                                               QualifiedType type,
                                               bool constexpr_variable,
                                               bool &constructed);
    bool zero_data(SemanticIndex node) const;
    SemanticIndex repeated_value(QualifiedType t, SemanticIndex element,
                                 TokenIndex at);
    /* the case or default label of switch body a jump with the kept value
       goes to, or 0 ([stmt.switch]/5) */
    SemanticIndex switch_target(SemanticIndex node, uint64_t value,
                                bool &found) const;
    /* [dcl.constexpr]/6: not_constant when no invocation of the
       constexpr function whose body is body can be a constant expression,
       whatever its arguments: the body evaluated with the parameters'
       values unknown fails before it depends on them */
    Constness potential_constant(SemanticIndex body);
    /* an object's place: objects[place], or elements[place & ~element_place]
       when element_place is set */
    static constexpr uint32_t element_place = 0x80000000u;
    ConstantValue &place_value(ConstantEvaluation &state, uint32_t place);
    const ConstantValue &place_value(const ConstantEvaluation &state,
                                     uint32_t place) const;
    bool place_read_only(const ConstantEvaluation &state, uint32_t place) const;
    bool place_unmodifiable(const ConstantEvaluation &state,
                            uint32_t place) const;
    /* the index in state.objects of the entity's object in the current
       frame, or no_frame_object */
    static constexpr uint32_t no_frame_object = UINT32_MAX;
    uint32_t frame_object(const ConstantEvaluation &state,
                          sema::Declared e_declared) const;
    /* the arithmetic type the evaluator computes in for t (none: one it has
       no rules for); a conversion and a binary operator on values */
    FundamentalType evaluated_type(QualifiedType t) const;
    Constness evaluate_conversion(ConstantValue &v, FundamentalType from,
                                  FundamentalType to);
    Constness evaluate_binary(uint8_t op, FundamentalType t,
                              FundamentalType right, FundamentalType result,
                              const ConstantValue &x, const ConstantValue &y,
                              ConstantValue &out);
    Constness evaluate_long_double_conversion(ConstantValue &v,
                                              FundamentalType from,
                                              FundamentalType to);
    Constness evaluate_long_double_binary(uint8_t op, FundamentalType result,
                                          const ConstantValue &x,
                                          const ConstantValue &y,
                                          ConstantValue &out);
    Constness evaluate_wide_binary(uint8_t op, FundamentalType t,
                                   FundamentalType right,
                                   FundamentalType result,
                                   const ConstantValue &x,
                                   const ConstantValue &y, ConstantValue &out);
    /* a value of the arithmetic type t as expression_meaning keeps it, and
       back */
    uint64_t kept_of(FundamentalType t, const ConstantValue &v) const;
    /* [bit.cast]/2: v, an object of type t, as its object representation
       bytes[0 .. sizeof t) (little-endian), set marking the bytes a value
       gives; false: a form not evaluated (a pointer, a virtual base, a
       bit-field, a long double) */
    bool bit_cast_store(const ConstantEvaluation &state, QualifiedType t,
                        const ConstantValue &v, uint8_t *bytes, uint8_t *set,
                        bool &forbidden) const;
    /* ... and the object of type t those bytes represent, its elements
       appended to state's; false: a byte it needs is not set or a form not
       evaluated */
    bool bit_cast_load(ConstantEvaluation &state, QualifiedType t,
                       const uint8_t *bytes, const uint8_t *set,
                       ConstantValue &out, bool &indeterminate);
    /* the unsigned integer type of `size` bytes (none: no such) */
    FundamentalType unsigned_of_size(uint64_t size) const;
    ConstantValue value_of(FundamentalType t, uint64_t kept) const;
    /* m's value as expression_meaning keeps it, from the evaluator's */
    void evaluated_meaning(ExpressionMeaning &m, const ConstantValue &v);
    /* whether m's 64 bits hold v of type t (a 128-bit integer may not) */
    bool value_kept_exactly(QualifiedType t, const ConstantValue &v) const;

    /* ---- initialization ([dcl.init]) ---- */
    struct InitializedValue {
        Constness evaluation = Constness::Unknown;
        uint64_t value = 0;
        /* the initialization in the semantic tree */
        SemanticIndex node;
    };
    AnalysisResult
    constant_initialized(SyntaxRef declaration, QualifiedType type,
                         InitializedValue &value,
                         Optional<sema::Variable> variable_handle = {});
    /* [basic.start.static]/2: a static variable's construction, evaluated */
    void constant_construction(sema::Variable variable, QualifiedType type,
                               InitializedValue &value);
    /* a variable declared with a placeholder type: its initializer
       analysed, the type deduced, the variable's type made it */
    bool plain_name(SyntaxElement d) const;
    /* the assignment-expression of an initializer "= E", "( E )" or
       "{ E }" (form: copy, direct, direct_list); false for another
       form */
    bool initializer_form(SyntaxElement init, SyntaxElement &clause,
                          InitForm &form) const;
    AnalysisResult deduced_initializer(SyntaxElement init, sema::Variable e,
                                       QualifiedType &type,
                                       InitializedValue &value);
    AnalysisResult deduced_initialization(SyntaxRef n, ExpressionMeaning &m,
                                          bool named, InitForm form,
                                          sema::Variable e, QualifiedType &type,
                                          InitializedValue &value);
    /* the object or reference of type type (an array of unknown bound gets
       its bound) initialized by the initializer node (a
       brace-or-equal-initializer, initializer or braced-init-list) */
    AnalysisResult initializer(SyntaxElement init, QualifiedType &type,
                               InitializedValue &result);
    AnalysisResult initialize_from(SyntaxRef at, SyntaxElement clause,
                                   QualifiedType &type, InitForm form,
                                   InitializedValue &result);
    AnalysisResult list_initialization(SyntaxRef list, QualifiedType &type,
                                       bool direct, InitializedValue &result);
    /* the initializer-clauses of the braced-init-list list; with packs, a
       pack expansion is its pattern once per element, packs[i] the element
       of clauses[i] (no_expansion for another clause), else it is not
       supported */
    AnalysisResult list_clauses(SyntaxRef list,
                                OwnedArray<SyntaxElement> &clauses,
                                Optional<OwnedArray<uint32_t> &> packs = {},
                                Optional<DesignationSet &> designated = {});
    /* [over.ics.list]/5: no expression in list is without an implicit
       conversion to the class target */
    bool list_elements_convert(SyntaxRef list, QualifiedType target);
    bool is_cast_to(SyntaxElement clause, uint32_t name) const;
    /* [over.ics.list]/5 and /8: whether the braced-init-list list can
       convert to the parameter type target (a class, an array): for
       std::initializer_list<X> and arrays of X with X an array, each
       element is a braced-init-list or string-literal that converts to X;
       no brace elision (the initialization's own) */
    bool overrides_element(SyntaxRef list, sema::Class c);
    bool list_sequence_possible(SyntaxRef list, QualifiedType target);
    /* a list's clause, or an expansion's pattern for one element */
    AnalysisResult expansion_expression(SyntaxElement clause, uint32_t pack,
                                        ExpressionMeaning &e);
    /* a specialization of std::initializer_list */
    bool list_initializer_list(QualifiedType t) const;
    /* the X of a std::initializer_list<X> */
    bool takes_initializer_list(QualifiedType function) const;
    bool initializer_list_element(QualifiedType t,
                                  QualifiedType &element) const;
    bool initializer_names_nothing(SyntaxRef init) const;
    AnalysisResult gather_clauses(SyntaxRef list, SyntaxRef node,
                                  OwnedArray<SyntaxElement> &clauses,
                                  Optional<OwnedArray<uint32_t> &> packs,
                                  Optional<DesignationSet &> designated);
    /* a clause with the designators chain[0 .. count) (none: count 0):
       appended to clauses and, when designated is given, to it */
    void append_clause(SyntaxElement clause, const SyntaxElement *chain,
                       uint32_t count, OwnedArray<SyntaxElement> &clauses,
                       Optional<OwnedArray<uint32_t> &> packs, uint32_t pack,
                       Optional<DesignationSet &> designated);
    AnalysisResult list_initialization_of(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
        QualifiedType &type, bool direct, InitializedValue &result);
    AnalysisResult
    complex_list_initialization(SyntaxRef list,
                                const OwnedArray<SyntaxElement> &clauses,
                                QualifiedType type, InitializedValue &result);
    AnalysisResult
    element_list_initialization(SyntaxRef list,
                                const OwnedArray<SyntaxElement> &clauses,
                                QualifiedType type, InitializedValue &result);
    AnalysisResult array_list_initialization(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
        QualifiedType &type, bool direct, InitializedValue &result);
    AnalysisResult scalar_list_initialization(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
        QualifiedType type, bool direct, InitializedValue &result);
    /* [dcl.init.list]/3.9, /3.10 for a reference: initialized from the
       single element it is reference-related to, else bound to a prvalue
       of the referenced type that the list initializes */
    AnalysisResult reference_list_initialization(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
        QualifiedType type, bool direct, InitializedValue &result);
    /* [dcl.init.list]/3 for a class: an aggregate's elements, each from
       its clause or from an empty list */
    /* [dcl.init.list]/3.5: whether {} of class c, which has constructors,
       is not value-initialization: it has no default constructor, and
       [over.match.list]/1.1 considers its initializer-list constructors
       with the empty list */
    bool empty_list_uses_constructors(sema::Class c) const;
    bool empty_list_runs_code(QualifiedType type) const;
    AnalysisResult class_list_initialization(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
        QualifiedType type, bool direct, InitializedValue &result);
    AnalysisResult constructor_list_initialization(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
        QualifiedType type, bool direct, InitializedValue &result);
    /* [dcl.init.aggr]/3.1 with C99's designators ([ext:gnu_designated_
       initializers]) */
    AnalysisResult designated_list_initialization(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses,
        const DesignationSet &designations, QualifiedType &type,
        InitializedValue &result);
    AnalysisResult designated_elements(SyntaxRef list,
                                       const OwnedArray<SyntaxElement> &clauses,
                                       const DesignationSet &designations,
                                       const OwnedArray<DesignatedItem> &items,
                                       QualifiedType &type,
                                       InitializedValue &result);
    /* the elements a designator selects of the aggregate target: first and
       last (an array range); through: the name is a member of the anonymous
       union or structure that is the element */
    AnalysisResult designator_elements(SyntaxRef list, SyntaxElement designator,
                                       const struct Type &target,
                                       const OwnedArray<sema::Field> &members,
                                       uint64_t bound, bool bound_known,
                                       uint64_t &first, uint64_t &last,
                                       bool &through);
    bool anonymous_member_declares(sema::Class cls, uint32_t name);
    /* [dcl.init.aggr]/5: an element no clause initializes */
    AnalysisResult omitted_element_checks(SyntaxRef list, QualifiedType element,
                                          bool has_default);
    /* the lookup_horizon for a default member initializer of cls */
    TokenIndex member_initializer_horizon(sema::Class cls) const;
    AnalysisResult member_default_in_aggregate(SyntaxRef list,
                                               Optional<sema::Class> owner,
                                               SyntaxRef default_initializer,
                                               QualifiedType member_type,
                                               InitializedValue &one);
    /* the default member initializers member_default_in_aggregate is
       analysing (one that needs itself, as FibTree's new FibTree{n-1}, is
       not analysed again) */
    OwnedArray<SyntaxRef> member_defaults_analysed;
    bool constructed_by_template(sema::Class c) const;
    AnalysisResult omitted_element_value(SyntaxRef list, QualifiedType element,
                                         SyntaxRef default_initializer,
                                         Optional<sema::Class> owner,
                                         InitializedValue &one);
    void aggregate_value(SyntaxRef list, QualifiedType type, Constness all,
                         const OwnedArray<SemanticIndex> &elements,
                         InitializedValue &result);
    AnalysisResult too_many_clauses(SyntaxRef list,
                                    const OwnedArray<SyntaxElement> &clauses,
                                    size_t next);
    void aggregate_class_elements(sema::Class c,
                                  OwnedArray<AggregateClassElement> &out) const;
    AnalysisResult aggregate_elements(SyntaxRef list,
                                      const OwnedArray<SyntaxElement> &clauses,
                                      size_t &next, QualifiedType type,
                                      InitializedValue &result);
    AnalysisResult
    parenthesized_values(SyntaxRef n, QualifiedType type,
                         OwnedArray<ExpressionMeaning> &arguments,
                         const OwnedArray<SyntaxElement> &written,
                         InitializedValue &result);
    AnalysisResult parenthesized_aggregate_initialization(
        SyntaxRef at, QualifiedType type,
        OwnedArray<ExpressionMeaning> &arguments, InitializedValue &result);
    /* [dcl.init.aggr]/2: an empty base class, an element with no field */
    AnalysisResult empty_base_element(SyntaxRef list,
                                      const OwnedArray<SyntaxElement> &clauses,
                                      size_t &next, QualifiedType element,
                                      bool aggregate);
    bool makes_no_effect(SemanticIndex n) const;
    AnalysisResult aggregate_element(SyntaxRef list,
                                     const OwnedArray<SyntaxElement> &clauses,
                                     size_t &next, QualifiedType element,
                                     InitializedValue &one);
    AnalysisResult aggregate_element_clause(
        SyntaxRef list, const OwnedArray<SyntaxElement> &clauses, size_t &next,
        QualifiedType element, InitializedValue &one, SyntaxElement clause,
        SyntaxRef at);
    AnalysisResult string_initialization(SyntaxRef at,
                                         const ExpressionMeaning &string,
                                         QualifiedType &type);
    AnalysisResult converting_reference_binding(SyntaxRef at,
                                                ExpressionMeaning &m,
                                                QualifiedType reference);
    AnalysisResult class_reference_binding(SyntaxRef at, ExpressionMeaning &m,
                                           QualifiedType reference);
    /* [dcl.init.ref]/4 (declaration/initializer.cpp) */
    bool reference_related(QualifiedType t1, QualifiedType t2,
                           bool &ambiguous) const;
    bool reference_compatible(QualifiedType t1, QualifiedType t2);
    AnalysisResult reference_binding(SyntaxRef at, ExpressionMeaning &m,
                                     QualifiedType reference);
    /* [dcl.init.list]/7: whether converting m to to narrows */
    AnalysisResult narrowing(SyntaxRef at, const ExpressionMeaning &source,
                             QualifiedType to, bool &narrows,
                             unsigned bit_field_width = 0);

    /* ---- classes ([class]) ---- */
    /* [class.pre]: a class-specifier, the class's type */
    AnalysisResult class_specifier(ClassSpecifier n, TypeIndex &type);
    AnalysisResult class_definition(SyntaxRef n, TypeIndex &type);
    AnalysisResult class_definition_body(SyntaxRef n, TypeIndex &type);
    /* the classes whose definition reported an error: clang marks them
       invalid and reports nothing further of their initializations */
    OwnedArray<sema::Class> classes_defined_with_errors;
    bool class_defined_with_errors(sema::Class c) const;
    bool is_local_class(sema::Declared c) const;
    bool names_local_class(SyntaxRef qualifier);
    /* [class.static.data]: the definition of a static data member */
    AnalysisResult
    static_member_definition(SyntaxRef declaration, TokenIndex id,
                             sema::Class qualifier, QualifiedType type,
                             const Specified &s, bool definition,
                             Optional<sema::Declared> &declared_entity);
    /* a type-name, or nested-name-specifier type-name (the node of a
       class-or-decltype, class-head-name ...), that shall name a class:
       the class, a typedef-name's included; the token of its name */
    AnalysisResult named_class(SyntaxElement name, SyntaxRef at,
                               Optional<sema::Declared> &c, TokenIndex &id);
    /* [dcl.type.simple]: nested-name-specifier type-name: the type and,
       for a typedef-name, its cv-qualifiers */
    AnalysisResult
    named_member_type(SyntaxRef n, TokenIndex t,
                      Optional<sema::Declared> e_declared, const char *citation,
                      TypeIndex &type, Qualifiers &cv,
                      bool allow_placeholder = false,
                      Optional<sema::Declared> naming_declared = {});
    Analysed<QualifiedType> qualified_type_name(SyntaxRef n,
                                                bool allow_placeholder = false);
    /* [dcl.enum]: an enum-specifier, the enumeration's type */
    AnalysisResult enum_specifier(SyntaxRef n, TypeIndex &type);
    sema::Enumeration make_enumeration(uint32_t name, sema::Scope scope,
                                       Optional<sema::Declared> hider_declared);
    /* [class.access]: an error for a member named without access */
    AnalysisResult member_access_allowed(TokenIndex t, sema::Declared e,
                                         Optional<sema::Class> through = {},
                                         Optional<sema::Class> naming = {});
    /* where an elaborated-enum-specifier is written: [dcl.type.elab]/2
       refuses a typedef-name of an enumeration there, [enum.udecl]/1
       (CWG2621) takes it */
    enum class ElaboratedEnumUse : uint8_t {
        TypeSpecifier,
        UsingEnumDeclaration
    };
    /* [dcl.type.elab]: the enumeration type (or a typedef-name's) e names */
    AnalysisResult elaborated_enum_type(SyntaxRef n,
                                        Optional<sema::Declared> e_declared,
                                        ElaboratedEnumUse use, TypeIndex &type);
    /* [dcl.enum]/1: the steps of an enum-specifier: its enum-head, the
       enumeration it declares and its enumerator-list */
    AnalysisResult enum_specifier_rules(SyntaxRef n, TypeIndex &type);
    Analysed<EnumHeadMeaning> enum_head(SyntaxRef n, const EnumParts &parts);
    /* [dcl.enum]/5: the underlying type of the enum-base, or the fixed one of
       a scoped enumeration */
    Analysed<Optional<FundamentalType>> enum_base(SyntaxRef n,
                                                  const EnumHeadMeaning &head);
    /* [dcl.enum]/3, /4, /11: the scope the enumeration is declared in */
    AnalysisResult enum_declaration_scope(const EnumHeadMeaning &head,
                                          sema::Scope &home);
    AnalysisResult check_enumeration_redeclaration(const EnumHeadMeaning &head,
                                                   sema::Enumeration previous);
    AnalysisResult enumeration_name_taken(SyntaxRef n,
                                          const EnumHeadMeaning &head,
                                          sema::Declared taken);
    /* [dcl.enum]/3, /6: the enumeration the enum-head declares, a new one or
       redeclared */
    Analysed<DeclaredEnumeration>
    declare_enumeration(SyntaxRef n, const EnumHeadMeaning &head);
    /* [temp.inst]/3: whether a scoped member enumeration's enumerator-list
       waits to be needed (DeferredMemberEnum) */
    bool defer_enumerator_list(SyntaxRef n, const EnumHeadMeaning &head,
                               sema::Enumeration enumeration);
    /* [dcl.enum]/1: the enumerator-list (the enumerator-definitions of the
       syntax, without their commas) and its closing brace */
    AnalysisResult enumerator_list(SyntaxRef n, const EnumHeadMeaning &head,
                                   const OwnedArray<SyntaxElement> &enumerators,
                                   sema::Enumeration enumeration);
    Analysed<EnumeratorSyntax> enumerator_syntax(SyntaxRef n,
                                                 SyntaxElement definition);
    Analysed<IntegralConstant>
    enumerator_initializer(SyntaxRef n, SyntaxElement init,
                           Optional<FundamentalType> fixed);
    Analysed<sema::EnumeratorValue>
    enumerator_value(SyntaxRef n, sema::EnumerationDefinition &definition,
                     const EnumeratorSyntax &syntax);
    /* [dcl.enum]/4: the enumeration a qualified enum-head-name refers to */
    AnalysisResult
    enumeration_previously_declared(NestedNameSpecifier nested_name_specifier,
                                    uint32_t identifier, TokenIndex at,
                                    sema::Scope &scope);
    /* [enum.udecl]/1 (CWG2621): a using-enum-declaration's simple-template-id,
       the type it names */
    Analysed<TypeIndex> enum_named_by_template_id(ElaboratedEnumSpecifier n);
    /* [dcl.type.elab]: enum identifier, the enumeration's type */
    Analysed<TypeIndex> elaborated_enum_specifier(ElaboratedEnumSpecifier n,
                                                  ElaboratedEnumUse use);
    /* [dcl.enum]: an enumerator named by an id-expression */
    AnalysisResult enumerator_value(TokenIndex t, sema::Enumerator e,
                                    ExpressionMeaning &m, FoundAs found_as);
    /* [dcl.type.elab]: class-key identifier, the class's type */
    AnalysisResult elaborated_type_specifier(ElaboratedTypeSpecifier n,
                                             TypeIndex &type);
    /* [class.mem]: one member-declaration of the class being defined */
    /* [temp.mem]/1: the member template n (a template-declaration) of
       class c */
    AnalysisResult member_template_declaration(sema::Class c,
                                               TemplateDeclaration n,
                                               Access access);
    AnalysisResult member_function_template(sema::Class c, SyntaxRef n,
                                            SyntaxRef definition,
                                            Access access);
    /* a call x.f(args), x->f<T>(args) or x.template f<T>(args) of a
       member function template ([temp.mem]/1): member_reference's object
       and the held name it found, with the template arguments as written,
       for member_template_call to deduce from the arguments */
    Optional<sema::Declared> member_template_name;
    ExpressionMeaning member_template_object;
    /* x.B::f<T>(): the object's class, whose member naming B it is for
       access ([class.access.base]/5); 0 when not qualified */
    EntityIndex member_template_through = 0;
    OwnedArray<SyntaxElement> member_template_written;
    SyntaxRef member_template_written_at = 0;
    /* the call of the functions and function templates held names
       ([over.call.func]/2, /3): object is the implied object argument
       (none: a static member's context), written the explicit template
       arguments of f<T>(...) */
    AnalysisResult explicit_object_member(sema::Class c, SyntaxRef declaration,
                                          const DeclaratorMeaning &m,
                                          bool declared_static,
                                          bool declared_virtual);
    bool counts_the_object(SyntaxRef parameters);
    bool overrides_but_for_object(sema::Function e, sema::Function g) const;
    AnalysisResult explicit_object_body(SyntaxRef n, sema::Class c,
                                        SyntaxElement body, bool members,
                                        uint32_t own_name);
    uint32_t explicit_object_members(sema::Declared held);
    AnalysisResult explicit_member_template_call(
        SyntaxRef n, sema::Declared held, const ExpressionMeaning &object,
        const OwnedArray<SyntaxElement> &arguments,
        OwnedArray<ExpressionMeaning> &early,
        Optional<const OwnedArray<SyntaxElement> &> written,
        SyntaxRef written_at, ExpressionMeaning &m,
        Optional<sema::Declared> through_declared);
    AnalysisResult
    member_template_call(SyntaxRef n, sema::Declared held,
                         Optional<const ExpressionMeaning &> object,
                         const OwnedArray<SyntaxElement> &arguments,
                         OwnedArray<ExpressionMeaning> &early,
                         Optional<const OwnedArray<SyntaxElement> &> written,
                         SyntaxRef written_at, ExpressionMeaning &m,
                         Optional<sema::Class> through = {});
    AnalysisResult bound_member_call(SyntaxRef n, sema::Function f,
                                     const ExpressionMeaning &object,
                                     const OwnedArray<SyntaxElement> &arguments,
                                     OwnedArray<ExpressionMeaning> &early,
                                     ExpressionMeaning &m,
                                     Optional<sema::Class> through = {});
    /* [over.match.funcs]/4: a static member function f called, the object
       expression (if any) evaluated and discarded */
    AnalysisResult
    static_member_call(SyntaxRef n, sema::Function f,
                       Optional<const ExpressionMeaning &> object,
                       const OwnedArray<SyntaxElement> &arguments,
                       OwnedArray<ExpressionMeaning> &early,
                       ExpressionMeaning &m,
                       Optional<sema::Class> through = {});
    /* [temp.arg.explicit]: the template-arguments of a simple-template-id
       (pack expansions marked in expansion) */
    SyntaxElement member_template_id(SyntaxRef n) const;
    AnalysisResult member_callee(SyntaxElement callee,
                                 Optional<sema::Declared> &held,
                                 Optional<sema::Declared> &named_in,
                                 OwnedArray<SyntaxElement> &written,
                                 SyntaxRef &written_at);
    AnalysisResult written_arguments_of(SyntaxElement id,
                                        OwnedArray<SyntaxElement> &written,
                                        OwnedArray<bool> &expansion);
    /* whether this names an object here: the function's own, or the
       enclosing function's of a lambda */
    bool has_this_object();
    bool nonstatic_overload_set_alone(TokenIndex t, sema::Function e);
    TemplateRef member_function_template_of(Optional<sema::Declared> held) const
    {
        return function_template_of(held, true);
    }
    /* the held name of the member function templates that the class
       member e found by name stands for: e itself when it is that name,
       the templates overloaded with the functions of e's chain
       (entity::member_templates), 0 if none */
    Optional<sema::Declared>
    member_templates_of(Optional<sema::Declared> e_declared) const;
    /* whether the member function templates the name e stands for are all
       non-static (and there is one) */
    bool
    nonstatic_member_templates_alone(Optional<sema::Declared> e_declared) const;
    bool after_typename(TokenIndex t) const;
    /* [namespace.udecl]/15: the member function templates of the held
       name `from` (a base class's), which a using-declaration brought into
       the class c, join the templates of the name of the class's own
       function head (its held name is made if it has none): copies of
       their records */
    bool no_own_member_templates(sema::Class c, sema::Function head) const;
    void introduce_member_templates(sema::Class c, sema::Function head,
                                    sema::Declared from_declared);
    AnalysisResult function_template_declarator(SyntaxRef definition,
                                                uint32_t lead,
                                                Optional<sema::Class> member_of,
                                                sema::Scope scope, Specified &s,
                                                DeclaratorMeaning &m,
                                                QualifiedType &type);
    AnalysisResult function_template_attributes(SyntaxRef n, const Specified &s,
                                                const DeclaratorMeaning &m,
                                                GnuFlags allowed,
                                                const char *subclause,
                                                GnuAttributeSet &g);
    bool nested_class_awaits(sema::Class c, SyntaxRef declaration,
                             Access access);
    AnalysisResult member_declaration(sema::Class c, MemberDeclaration m,
                                      Access access,
                                      OwnedArray<SyntaxRef> &bodies);
    AnalysisResult
    member_declaration_with_specifiers(sema::Class c, SyntaxRef node,
                                       Access access,
                                       OwnedArray<SyntaxRef> &bodies);
    AnalysisResult member_declarator_constraint(sema::Class c, SyntaxRef n,
                                                SyntaxElement d,
                                                SyntaxElement clause,
                                                bool &satisfied);
    AnalysisResult unordered_constraints(sema::Class c, SyntaxRef at,
                                         sema::Function f);
    AnalysisResult member_declarators(sema::Class c, SyntaxRef n,
                                      const Specified &s, Access access,
                                      uint32_t first,
                                      OwnedArray<SyntaxRef> &bodies);
    AnalysisResult member_declarator_attributes(SyntaxRef declaration,
                                                DeclaratorMeaning &m,
                                                QualifiedType &type);
    AnalysisResult member_declarator(sema::Class c, SyntaxRef declaration,
                                     SyntaxElement d, const Specified &s,
                                     Access access, bool definition,
                                     bool initialized = false);
    /* the body of a member function defined in its class, analysed at the
       end of the class ([class.mem]/6: a complete-class context) */
    AnalysisResult member_function_body(sema::Class c, SyntaxRef definition);
    /* a used body: ill_formed when it is for these arguments,
       unsupported when the analysis does not follow it (*failure its
       body_failures index plus one, if any) */
    AnalysisResult instantiated_member_body(sema::Class c, SyntaxRef definition,
                                            bool used = false,
                                            Optional<uint32_t &> failure = {});
    /* [temp.inst]/4: inside instantiated_member_body, a body of an
       implicit instantiation's member not known to be used, or a
       definition only such a body wanted (instantiation_record::quiet):
       what it instantiates is as quiet */
    uint32_t quiet_member_bodies = 0;
    AnalysisResult member_function_definition(sema::Class c,
                                              FunctionDefinition definition);
    /* [expr.ref]: the member e of the object m (a glvalue of class type) */
    AnalysisResult member_access(TokenIndex at, sema::Declared e,
                                 ExpressionMeaning &m,
                                 Optional<sema::Class> written_class = {},
                                 Optional<sema::Scope> bound_in = {},
                                 Optional<sema::Scope> reachable_in = {});
    /* [class.mfct.non-static]/2: a name of a non-static member used in a
       member function: (*this).name */
    AnalysisResult implicit_member_access(TokenIndex at,
                                          sema::FieldOrFunction e,
                                          ExpressionMeaning &m,
                                          Optional<sema::Class> naming = {});
    bool overload_set_called(TokenIndex t, sema::Declared e) const;
    /* [class.access]: whether a member with this access can be named
       here */
    bool accessible(sema::Declared member,
                    Optional<sema::Class> object_class = {}) const;
    bool parameter_destructor_unusable(QualifiedType parameter) const;
    bool accessible_through(sema::Declared member,
                            Optional<sema::Class> object_class,
                            Optional<sema::Class> naming = {}) const;
    bool accessible_here(sema::Declared member_declared,
                         Optional<sema::Class> object_class) const;
    /* [class.access.base]/5: a member of class declared with access
       access named in class naming */
    bool accessible_named_in(sema::Class naming, sema::Class declared,
                             Access access, uint32_t name = 0) const;
    /* name (when given): a using-declaration of that name in a class
       between naming and declared gives the member that class's access */
    Access access_as_member_of(sema::Class naming, sema::Class declared,
                               Access access, uint32_t name = 0) const;
    bool accessible_at_here(sema::Class naming, Access access) const;
    AnalysisResult base_member_type_access(TokenIndex t, sema::Declared e,
                                           const LookupResult &found);
    /* [temp.spec]/6: set while the names of the declaration of an explicit
       instantiation or explicit specialization are analysed (accessible()
       ignores access then); the parts the paragraph checks clear it:
       a base-clause, member-specification,
       default argument, enumerator-list and initializer, an instantiation
       the declaration causes; a function body is function_state.active */
    bool explicit_declaration_names = false;
    /* [class.derived]: class c's base class subobject of class base,
       found through c's bases (0 if base is no base of c, or either is no
       class); ambiguous when more than one path leads to it
       ([class.member.lookup]) */
    Optional<sema::Field> base_step(Optional<sema::Class> c, sema::Class base,
                                    bool &ambiguous) const;
    Optional<sema::Class> virtual_route(sema::Class c, sema::Class base) const;
    bool virtual_base_accessible(sema::Class c, sema::Class v) const;
    bool public_path_to(sema::Class c, sema::Class v) const;
    AnalysisResult to_virtual_base(TokenIndex at, sema::Class c, sema::Class v,
                                   ExpressionMeaning &m,
                                   bool check_access = true);
    /* [class.member.lookup]: name looked up in class c and its bases;
       ambiguous when found in more than one base */
    bool names_template_argument(sema::Class c, uint32_t name,
                                 sema::Declared e) const;
    Optional<sema::Declared>
    class_member_lookup(sema::Class c, uint32_t name, bool &ambiguous,
                        LookupFilter filter = LookupFilter::Any) const;
    /* what a member lookup found: the declaration and the scope whose
       binding of the name it is (a using-declaration's class, not the
       scope of the entity it names; none for an injected-class-name or a
       declaration chosen by dominance) */
    struct MemberFound {
        Optional<sema::Declared> declared;
        Optional<sema::Scope> bound_in;
        /* the same declaration reached through another base class: the
           scope of its binding there, when that base is accessible
           (accessible_named_in), [impl.clang] */
        Optional<sema::Scope> reachable_in;
    };
    MemberFound
    class_member_found(sema::Class c, uint32_t name, bool &ambiguous,
                       LookupFilter filter = LookupFilter::Any) const;
    MemberFound
    base_member_found(sema::Class c, uint32_t name, bool &ambiguous,
                      LookupFilter filter = LookupFilter::Any) const;
    /* the same without c's own declarations */
    Optional<sema::Declared>
    base_member_lookup(sema::Class c, uint32_t name, bool &ambiguous,
                       LookupFilter filter = LookupFilter::Any) const;
    bool proven_member_ambiguity(sema::Class c, uint32_t name,
                                 LookupFilter filter) const;
    AnalysisResult ambiguous_member_name(TokenIndex t);
    /* (base_member_lookup's merge of the direct bases' lookups) */
    MemberFound
    base_member_merge(sema::Class c, uint32_t name, bool &ambiguous,
                      LookupFilter filter = LookupFilter::Any) const;
    /* [class.member.lookup]/6.1: the one declaration of name in c's base
       class subobjects that no other subobject declaring it hides, 0 when
       there are more; proven when they are declarations of different
       entities analysis knows (else they may be one) */
    Optional<sema::Declared>
    dominant_member(sema::Class c, uint32_t name, bool &proven,
                    LookupFilter filter = LookupFilter::Any) const;
    struct SubobjectNode {
        sema::Class of;
        uint32_t first_base = 0, base_count = 0; /* in the graph's edges */
        bool virtual_base = false;
    };
    void subobject_graph(sema::Class c, OwnedArray<SubobjectNode> &nodes,
                         OwnedArray<uint32_t> &edges) const;
    bool subobject_reaches(const OwnedArray<SubobjectNode> &nodes,
                           const OwnedArray<uint32_t> &edges, uint32_t from,
                           uint32_t to) const;
    /* the glvalue m of a class derived from base converted to its base
       class subobject ([expr.ref]/6.2 through [class.derived]/1) */
    bool lexically_enclosed_in(sema::Class inner, sema::Class outer) const;
    AnalysisResult to_base(TokenIndex at, sema::Class base,
                           ExpressionMeaning &m, bool check_access = true,
                           bool ambiguity_error = false);
    Optional<sema::Field>
    direct_base_by_microsoft_extension(sema::Class from, sema::Class to) const;
    /* m as its class's own base class subobject e (a direct base's or a
       virtual base's entity), no conversion */
    AnalysisResult base_subobject_of(TokenIndex at, sema::Field e,
                                     ExpressionMeaning &m);
    AnalysisResult nonvirtual_base_subobject(TokenIndex at, sema::Class c,
                                             sema::Field step,
                                             ExpressionMeaning &m);
    /* the base-clause of class c ([class.derived]) */
    AnalysisResult base_clause(sema::Class c, BaseClause n,
                               StandardKeyword key);
    /* [conv.ptr]/3: the pointer m to class from as a pointer to its base
       to, of type type */
    bool member_introduced_by_using(sema::Function f, sema::Class c) const;
    AnalysisResult vector_conditional(SyntaxRef n, ExpressionMeaning &c,
                                      ExpressionMeaning &m);
    AnalysisResult object_to_member_class(TokenIndex at, sema::Function member,
                                          SemanticIndex &object);
    AnalysisResult pointer_to_base(TokenIndex at, sema::Class from,
                                   sema::Class to, QualifiedType type,
                                   ExpressionMeaning &m);
    /* [conv.ptr]/3: whether the base step of class c is accessible */
    AnalysisResult base_pointer_access(TokenIndex at, sema::Class c,
                                       sema::Field step);
    /* [expr.static.cast]/11: the pointer m to class from as a pointer to
       its derived class to, of type type */
    AnalysisResult pointer_to_derived(TokenIndex at, sema::Class from,
                                      sema::Class to, QualifiedType type,
                                      ExpressionMeaning &m);
    /* the non-virtual bases from class c to its base, outermost first */
    bool covariant_override(TypeIndex base_function, TypeIndex function);
    bool base_step_accessible(sema::Field step);
    bool nonvirtual_path(sema::Class c, sema::Class base,
                         OwnedArray<sema::Field> &steps) const;
    AnalysisResult accessible_path(TokenIndex at, sema::Class derived,
                                   sema::Class base, bool access,
                                   const char *label,
                                   OwnedArray<sema::Field> &steps);
    /* [expr.cast]/4: whether class c has one base subobject base, on a
       non-virtual path */
    bool single_nonvirtual_path(sema::Class c, sema::Class base) const;
    /* the pointer m between class derived and its base on a non-virtual
       path, to type, to the base or to the derived class */
    AnalysisResult pointer_along_path(TokenIndex at, sema::Class derived,
                                      sema::Class base, QualifiedType type,
                                      bool to_derived, bool access,
                                      ExpressionMeaning &m);
    AnalysisResult defaulted_or_deleted_special_member(
        sema::Class c, SyntaxRef n, SyntaxElement d, SyntaxElement body,
        Access access, bool constexpr_specified, bool virtual_specified,
        bool explicit_specified, bool constrained = false);
    AnalysisResult defaulted_copy_assignment(sema::Class c, SyntaxRef n,
                                             SyntaxElement d,
                                             const Specified &s, Access access);
    AnalysisResult static_member_initializer(SyntaxRef declarator,
                                             sema::Variable e,
                                             SyntaxElement init,
                                             const Specified &s);
    bool aggregate_value_stored(sema::Class c, SemanticIndex value) const;
    bool aggregate_built_in_place(SemanticIndex value) const;
    /* [class.union.anon]/1: the default member initializers of an anonymous
       union's (or anonymous struct's) members, run in the constructor of the
       enclosing class as clang does (the unnamed class has no constructor of
       its own): a block of them, nested anonymous classes included.  A
       member a mem-initializer designates gets that initialization in place
       of its default one */
    struct DesignatedInitialization {
        Optional<sema::Field> member;
        SemanticIndex statement;
    };
    AnalysisResult default_array_initialization(TokenIndex at, sema::Field m,
                                                SemanticIndex &statement);
    bool member_designated(
        sema::Field m,
        const OwnedArray<DesignatedInitialization> &designated) const;
    bool variant_initialized(sema::Field m) const;
    bool default_initializer_names_later_member(sema::Class c) const;
    AnalysisResult anonymous_member_initializers(
        TokenIndex at, sema::Class anonymous,
        const OwnedArray<DesignatedInitialization> &designated,
        SemanticIndex &statement);
    AnalysisResult default_member_initializer(TokenIndex at, sema::Field e,
                                              SemanticIndex &statement);
    /* the subobject e (a base or a non-static data member) of *this */
    AnalysisResult subobject(TokenIndex at, sema::Field e,
                             ExpressionMeaning &m);
    /* [class.base.init]/13: c's virtual bases, direct bases, then its
       non-static data members, in the order they are constructed */
    void construction_order(sema::Class c,
                            OwnedArray<sema::Field> &order) const;
    /* the subobject object's initialization from value: its bytes, stored
       as by an assignment, a statement; initializes: value is a prvalue
       of the class that initializes the subobject itself ([dcl.init]/17.6.1,
       the assignment node's c is 1: lowering does not materialize it) */
    SemanticIndex subobject_store(const ExpressionMeaning &object,
                                  QualifiedType type, TokenIndex at,
                                  SemanticIndex value,
                                  bool initializes = false);
    /* a block of the statements */
    SemanticIndex complete_object(SemanticIndex statement);
    SemanticIndex block_statement(TokenIndex at,
                                  const OwnedArray<SemanticIndex> &statements);
    /* the element array[array_index] of the array glvalue array (of
       elements of type element), an lvalue or (category) an xvalue, in
       the body of an array_loop */
    /* an array of arrays' elements as one sequence ([dcl.array]/6): the
       count of the innermost elements and their type; false for no array
       or one of unknown or zero bound */
    bool flattened_array(QualifiedType type, uint64_t &count,
                         QualifiedType &element) const;
    ExpressionMeaning array_element_at_index(TokenIndex at, SemanticIndex array,
                                             QualifiedType element,
                                             ValueCategory category);
    /* an array_loop over count elements running body, last first when
       reverse */
    SemanticIndex array_loop_statement(TokenIndex at, uint64_t count,
                                       bool reverse, SemanticIndex body);
    /* the classes of the bases and members (arrays' elements) of c */
    /* [class.dtor]/9: whether class c's implicit destructor is constexpr
       (it satisfies a constexpr destructor's requirements); marks it so */
    bool implicit_destructor_constexpr(sema::Class c, unsigned depth = 0);
    void subobject_classes(sema::Class c, OwnedArray<sema::Class> &out,
                           bool with_empty_arrays = true) const;
    /* [class.default.ctor]/4, [class.dtor]/11: what an implicitly
       defined constructor or destructor of c would do that analysis does
       not; checked when c is complete */
    AnalysisResult implicit_special_members(sema::Class c, SyntaxRef n);
    /* c's implicitly-declared kind; a copy's source is X& when nonconst,
       else const X& */
    sema::Function declare_implicit(sema::Class c, ImplicitMember kind,
                                    bool nonconst = false);
    void append_constructor(sema::Class c, sema::Function f, bool uncalled);
    bool user_declares_constructor(sema::Class c) const;
    bool inherits_trivial_default(sema::Class c) const;
    void declare_implicit_constructors(sema::Class c);
    AnalysisResult implicit_constructors(sema::Class c, SyntaxRef n);
    AnalysisResult implicit_definitions(sema::Class c, SyntaxRef n);
    AnalysisResult
    define_defaulted_special_member(sema::Class c, sema::Function f,
                                    SyntaxRef n,
                                    bool after_declaration = false);
    sema::Function declare_assignment(sema::Class c, ImplicitMember kind,
                                      Qualifiers source_cv);
    bool implicit_is_bytewise(sema::Class c, bool constructs) const;
    bool old_microsoft_moves() const;
    bool copy_deleted_by_move(sema::Class c, ImplicitMember kind) const;
    bool declares_implicit_move(sema::Class c, ImplicitMember kind) const;
    void implicit_assignments(sema::Class c, bool named = false);
    AnalysisResult named_assignment_operators(sema::Class c, SyntaxRef at);
    AnalysisResult implicit_assignment_definitions(sema::Class c, SyntaxRef n,
                                                   bool named = false);
    /* which function a special member of class c calls for a subobject, and
       what c's own member is for it (class/special-members.cpp) */
    struct SpecialMemberChoice {
        /* Unknown: overload resolution needs what analysis does not do */
        enum class Use : uint8_t { Unknown, Usable, Deleted };
        Use use = Use::Unknown;
        bool trivial = false, non_throwing = false;
    };
    struct SpecialMemberJudgement {
        bool deleted = false, trivial = true, non_throwing = true;
    };
    void keep_most_constrained(const OwnedArray<sema::Function> &functions);
    void yield_if_ignored(sema::Function f,
                          const OwnedArray<sema::Function> &functions);
    SpecialMemberChoice try_special_member(QualifiedType type,
                                           ImplicitMember kind,
                                           Qualifiers source_cv);
    SpecialMemberChoice choose_special_member(sema::Class c, sema::Field e,
                                              ImplicitMember kind,
                                              Qualifiers source_cv);
    SpecialMemberJudgement
    judge_special_member(sema::Class c, ImplicitMember kind,
                         Qualifiers source_cv,
                         Optional<sema::Field> inherited_field = {});
    static bool assigns(ImplicitMember kind);
    static ImplicitMember copying(ImplicitMember kind);
    bool trivially_declared(sema::Class c, ImplicitMember kind,
                            bool usable = false) const;
    /* a special member is judged without its exception specification */
    bool exceptions_unasked = false;
    void judge_member(sema::Class c, sema::Function f, ImplicitMember kind);
    void every_constructor(sema::Class c,
                           OwnedArray<sema::Function> &out) const;
    bool is_special_member(sema::Class c, sema::Declared f,
                           ImplicitMember kind) const;
    bool user_declared_destructor(sema::Class c) const;
    bool bytewise_member(sema::Class c, ImplicitMember kind) const;
    bool ignored_by_overload_resolution(sema::Function f) const;
    Optional<sema::Function> user_declared_member(sema::Class c,
                                                  ImplicitMember kind) const;
    bool defaults_member(sema::Class c, ImplicitMember kind) const;
    bool copies_from_const(sema::Class c, ImplicitMember kind) const;
    bool subobjects_copy_from_const(sema::Class c, ImplicitMember kind) const;
    AnalysisResult defaulted_assignment_definition(SyntaxRef n,
                                                   sema::Function f);
    AnalysisResult implicit_assignment_body(sema::Class c, SyntaxRef n,
                                            sema::Function f,
                                            QualifiedType returns);
    AnalysisResult implicit_assignment(sema::Class c, SyntaxRef n,
                                       sema::Variable source, bool move,
                                       OwnedArray<SemanticIndex> &statements);
    /* [namespace.udecl]/3: the using-declarations of constructors of class
       c's direct bases, kept until its closing } (inherit_constructors) */
    struct InheritingDeclaration {
        sema::Class c;
        EntityIndex base = 0;
        TokenIndex at = 0;
    };
    OwnedArray<InheritingDeclaration> inheriting;
    /* the inheriting constructors made for the specializations of inherited
       constructor templates (inherit_specialization) */
    struct InheritedSpecialization {
        sema::Class c;
        sema::Function inner, constructor;
    };
    OwnedArray<InheritedSpecialization> inherited_specializations;
    AnalysisResult inherit_specialization(SyntaxRef at, sema::Class c,
                                          Optional<sema::Declared> &chosen);
    /* the constraints being checked, template and arguments as a key
       (template_constraints_satisfied): one that needs its own
       satisfaction is the program's error ([temp.constr.constr]; clang's
       "satisfaction of constraint depends on itself"), not analysed */
    OwnedArray<uint32_t> constraints_in_progress;
    /* the type-constraints of placeholder types ([dcl.spec.auto]/1): a
       placeholder's "named concept" is the position plus one of its
       type-constraint here, 0 for none */
    struct PlaceholderConstraintEntry {
        SyntaxElement constraint;
        /* the concept it names alone (C auto), for the mangling; 0 when
           the type-constraint has arguments or a qualifier */
        Optional<sema::Declared> named;
    };
    OwnedArray<PlaceholderConstraintEntry> placeholder_constraints;
    /* two placeholders of one kind, each constrained by the same concept */
    bool same_constrained_placeholder(QualifiedType x, QualifiedType y) const;
    AnalysisResult inheriting_using(UsingDeclarator n, TokenIndex at,
                                    sema::Class base);
    AnalysisResult inherit_constructors(sema::Class c, SyntaxRef n);
    AnalysisResult inherited_base_construct(TokenIndex at,
                                            const struct InheritedCall &call,
                                            sema::Field base,
                                            SemanticIndex &statement);
    /* a function whose definition analysis makes itself (an implicit
       special member, a closure type's __invoke and conversion function):
       its parameter scope, the scope it is in, its parameters (with a
       this_type, the this parameter first) */
    struct SynthesizedFunction {
        sema::Function function;
        EntityIndex scope = 0, outer_scope = 0;
        OwnedArray<uint32_t> parameters;
    };
    TokenIndex default_constructor_location(sema::Function f,
                                            TokenIndex otherwise);
    void begin_synthesized(SynthesizedFunction &s, sema::Function f,
                           QualifiedType returns, QualifiedType this_type);
    /* a variable of the parameter scope; a parameter is appended */
    sema::Variable synthesized_variable(SynthesizedFunction &s, QualifiedType t,
                                        bool parameter);
    /* the function-body of block (with a constructor's member
       initializations and a destructor's destructions), the definition
       recorded, the function's state left */
    void finish_synthesized(SynthesizedFunction &s, SyntaxRef declaration,
                            TokenIndex at, SemanticIndex block,
                            SemanticIndex members = {},
                            SemanticIndex destructions = {});
    AnalysisResult implicit_copy(sema::Class c, SyntaxRef n,
                                 sema::Variable source, SemanticIndex &built,
                                 bool move = false);
    /* [class.dtor]/13: after the body of the destructor of class c, the
       destructors of its members and bases, in the reverse order of
       their construction */
    SemanticIndex subobject_destructions(sema::Class c, TokenIndex at);
    /* whether the destructor of a class type's temporary is usable here:
       none, or accessible (no check of it exists for temporaries yet) */
    bool result_destructible(QualifiedType t) const;
    /* [dcl.init]/7: whether the class is const-default-constructible */
    bool const_default_constructible(sema::Class c) const;
    /* a class prvalue that is an aggregate's initializer list (T{...})
       or its value-initialization: as an operand that needs an object (a
       member access, a reference binding, a conversion to a base) it is a
       temporary lowering has no rule for yet ([class.temporary]) */
    bool aggregate_prvalue(const ExpressionMeaning &m) const
    {
        return m.category == ValueCategory::Prvalue && m.node &&
               (semantics[m.node].kind == SemanticNode::Kind::InitializerList ||
                semantics[m.node].kind == SemanticNode::Kind::Zero);
    }
    /* [class.temporary]/6: the initializer of a declared variable is being
       analysed (declared_initializer), and the binding of its reference
       (binding_extends) extends the lifetime of a temporary, which at
       namespace scope has static storage: the reference's own, not one of
       a call's arguments */
    bool declared_initializer = false;
    bool trivial_zero_initialized(sema::Class c);
    bool binding_extends = false;
    /* a lambda's closure prvalue that a reference binds to (initializer.cpp) */
    bool closure_prvalue_binding(const ExpressionMeaning &m) const;
    /* [dcl.init.aggr]/1: whether the class is an aggregate */
    bool is_aggregate(sema::Class c) const;
    /* the class whose member function is analysed now, 0 if none */
    Optional<sema::Class> current_class() const;
    /* [dcl.meaning]/1: a member function of qualifier defined outside its
       class */
    AnalysisResult constexpr_redeclaration(TokenIndex id, sema::Function prior,
                                           bool specified);
    AnalysisResult compatible_exceptions(TokenIndex id, sema::Declared prior,
                                         ExceptionSpecification now);
    AnalysisResult mismatched_exceptions(TokenIndex id);
    AnalysisResult member_redeclaration(SyntaxRef declaration, TokenIndex id,
                                        sema::Class qualifier,
                                        QualifiedType type, const Specified &s,
                                        ExceptionSpecification exceptions,
                                        bool definition);
    /* [class.ctor], [class.dtor]: a member-declaration without a
       decl-specifier-seq: a constructor or destructor of c */
    /* whether the constraint of f, a member function whose trailing
       requires-clause was left for its use (constraint_pending), is not
       satisfied; evaluated now, once */
    bool constraint_unsatisfied_now(sema::Function f);
    /* the class whose body is being defined was named while another class
       is defined (class_definition_body's postpone) */
    bool defining_class_postponed = false;
    /* the exception specifications of members with a constraint_pending */
    OwnedArray<PendingNoexcept> lazy_noexcepts;
    AnalysisResult special_member_attributes(SyntaxElement declaration,
                                             GnuAttributeSet &g);
    AnalysisResult special_member_declarator(
        sema::Class c, SyntaxRef declaration, SyntaxElement d, Access access,
        bool definition, bool constexpr_specified = false,
        bool virtual_specified = false, bool explicit_specified = false,
        bool inline_specified = false);
    /* virtual_specified: in a class, where virtual is one of them */
    bool function_specifiers_only(SyntaxRef seq, bool &constexpr_specified,
                                  Optional<bool &> virtual_specified = {},
                                  Optional<bool &> explicit_specified = {},
                                  Optional<bool &> inline_specified = {});
    /* the function-body of a constructor or destructor definition
       (last_declared): ctor-initializer_opt compound-statement */
    AnalysisResult special_member_body(FunctionDefinition definition,
                                       FunctionBody body);
    /* [dcl.meaning]/1: Class::Class or Class::~Class defined outside the
       class: the function-definition n without a decl-specifier-seq */
    AnalysisResult special_member_definition(SyntaxRef n, uint32_t at);
    AnalysisResult added_special_defaults(SyntaxRef n, sema::Class c,
                                          sema::Function k);
    AnalysisResult cxx03_union_members(sema::Class c, SyntaxRef n);
    AnalysisResult anonymous_union_member(sema::Scope c, SyntaxRef n,
                                          const Specified &s, Access access);
    AnalysisResult bind_anonymous_members(sema::Scope c, SyntaxRef n,
                                          sema::Class u);
    /* whether the declarator d with no decl-specifier-seq declares a
       constructor or destructor of c */
    bool declares_special_member(sema::Class c, SyntaxElement d) const;
    /* the node, marked */
    void zero_initialized(QualifiedType type, TokenIndex at,
                          InitializedValue &result);
    SemanticIndex mark_value_initialization(SemanticIndex node);
    AnalysisResult immediate_construction(SyntaxRef at, QualifiedType type,
                                          InitializedValue &result,
                                          bool into_object);
    /* [over.match.ctor]: the constructor of class c that initializes an
       object from the analysed arguments, the construct node made (its
       object a) */
    AnalysisResult construct(
        SyntaxRef at, QualifiedType type,
        OwnedArray<ExpressionMeaning> &arguments, SemanticIndex object,
        InitializedValue &result, bool copy = false,
        Optional<const OwnedArray<SyntaxElement> &> written_arguments = {},
        bool nested_list = false);
    /* [expr.type.conv]: C(expression-list) or C{} of the class c */
    AnalysisResult class_conversion(SyntaxRef n, sema::Class c,
                                    ExpressionMeaning &m);
    /* ... the prvalue of class c direct-initialized by the arguments */
    bool derived_from(sema::Class derived, sema::Class base);
    AnalysisResult class_direct_initialization(
        SyntaxRef n, sema::Class c, OwnedArray<ExpressionMeaning> &arguments,
        ExpressionMeaning &m,
        Optional<const OwnedArray<SyntaxElement> &> written_arguments = {});
    /* the expressions of an expression-list, analysed */
    AnalysisResult expression_list_meanings(
        SyntaxElement list, OwnedArray<ExpressionMeaning> &out,
        Optional<OwnedArray<SyntaxElement> &> written = {});
    /* the class whose member-specification is analysed, 0 if none */
    Optional<sema::Class> defining_class;
    /* [class.access]/6: the class a member's qualified declarator-id
       nominates while its declaration is analysed, 0 otherwise (declarator_access_class) */
    Optional<sema::Scope> access_class;
    /* [class.friend]/2, [class.access]/6: the class template whose
       template-head is analysed (its scope and name, 0: none): a friend
       class template of that name is the befriended entity, whose head may
       use the granting class's private names */
    struct ClassHeadContext {
        Optional<sema::Scope> scope;
        uint32_t name = 0;
        /* the head of a function template's declaration: only a friend
           template of the name is its friend */
        bool template_head = false;
    };
    ClassHeadContext friend_head;
    /* [class.access]/6: the name an unqualified function declarator at
       namespace scope declares, while its declaration is analysed: a friend
       function of that name may be named by its return and parameter
       types */
    ClassHeadContext friend_function_head;
    ClassHeadContext declarator_function_name(SyntaxRef declaration);
    ClassHeadContext declarator_template_qualifier(SyntaxRef declaration) const;
    bool friend_names_class(const FriendRecord &f, sema::Scope scope,
                            uint32_t name) const;
    Optional<sema::Class> declarator_access_class(SyntaxRef declaration) const;
    Optional<sema::Class> qualifier_class(NestedNameSpecifier nested) const;
    /* the tokens of the member-specification of the class being defined
       (class_specifier), 0 outside one */
    TokenIndex defining_members_first = 0, defining_members_end = 0;
    /* [class.mem]/6: whether a name the noexcept-specifier n of a member
       function uses may be declared later in the class, where a complete-
       class context would find it */
    bool noexcept_names_later_member(SyntaxRef n);
    /* whether an identifier token of member is name.  A member asked about
       often has its identifiers kept as (node + 1) << 32 | name pairs
       (name UINT32_MAX: the member is indexed), open addressing; how often
       each member was asked, by node */
    bool member_writes_name(SyntaxElement member, uint32_t name);
    OwnedArray<uint64_t> member_name_pairs;
    size_t member_name_pairs_used = 0;
    OwnedArray<uint8_t> member_name_asks;
    bool member_name_pair(uint64_t key, bool insert);
    /* noexcept_names_later_member's count, per name, of the identifiers of
       defining_members_first..end that are no use (names_template_or_scope)
       there: made once per region */
    struct MemberNameCounts {
        TokenIndex first, end;
        OwnedArray<uint32_t> names;
        OwnedArray<uint32_t> counts;
        uint32_t used = 0;
    };
    MemberNameCounts member_name_counts;
    uint32_t &member_name_count(uint32_t name);
    uint32_t member_names_declaring(uint32_t name);
    bool names_template_or_scope(TokenIndex t) const;
    /* [ext:gnu_attributes] the alignment aligned attributes after a
       class-specifier's closing brace ask of the class the
       decl-specifier-seq defines (GCC: they apply to the type), 0 if none;
       class_specifier takes it before the class is laid out */
    uint32_t trailing_class_alignment = 0;
    /* ... and its other attributes (gnu_packed) */
    GnuFlags trailing_class_flags;
    /* the access of the member-declaration analysed (an enumeration's and
       its enumerators' in a class) */
    Access declaration_access = Access::Public;
    /* [dcl.typedef] in a class: a member typedef-name */
    AnalysisResult member_typedef(sema::Class c, SyntaxRef declaration,
                                  const TypedefMeaning &t, Access access);
    AnalysisResult member_bit_field(sema::Class c, SyntaxRef declaration,
                                    SyntaxElement d, const Specified &s,
                                    Access access);

    /* the declaration analysed now, for the expressions' records */
    SyntaxRef current_declaration = 0;
    /* the scope analysis is in: 0 the global namespace, else a
       block_scope entity */
    sema::Scope current_scope{sema::indexed, EntityIndex{}};
    /* the entity the last declarator declared */
    Optional<sema::Declared> last_declared;
    /* [except.throw]: the first entity made inside the innermost try-block being analysed (an implicitly movable
       operand of a throw-expression is one declared since), 0: none */
    size_t try_entities = 0;
    /* where claims about the expressions analysed now go
       (analysed_expression::place), the scope there, and whether
       declarations analysed now can have claims after them */
    TokenIndex claim_place = 0;
    sema::Scope claim_scope{sema::indexed, EntityIndex{}};
    /* the scope that places no claims (claim_scope while an enumerator-list
       is analysed) */
    static sema::Scope no_claim_scope()
    {
        return {sema::indexed, EntityIndex{UINT32_MAX}};
    }
    bool declarations_claimable = true;

    /* ---- statements ([stmt]) ---- */
    /* a point of a function body: the innermost scope there, and a token
       at it (later tokens are later points) */
    struct JumpPoint {
        Optional<sema::Scope> scope;
        TokenIndex at = 0;
        /* [except.handle]/2: the try-block or handler it is in (1-based
           into semantic_analysis::jump_region_parents, 0 none) */
        uint32_t region = 0;
    };
    /* [except.handle]/2: each region's enclosing one, kept for the whole
       analysis (function_context is copied at every instantiation) */
    OwnedArray<uint32_t> jump_region_parents;
    struct LabelRecord {
        uint32_t name = 0;
        JumpPoint point;
        bool analysed = false;
    };
    /* [ext:gnu_local_labels] a label declared with __label__ in a block: the
       block's tokens, and the name its label and gotos have in the function
       (a number joined to the spelling, which no label of the source has) */
    struct LocalLabel {
        uint32_t name = 0, renamed = 0;
        TokenIndex begin, end;
    };
    struct GotoRecord {
        uint32_t name = 0;
        JumpPoint point;
        SyntaxRef node = 0;
        /* written goto *&&label, in this handler's region (0 none) */
        uint32_t computed_in_handler = 0;
    };
    /* the scoped enumeration type of the switch condition just analysed (an
       unscoped one's adjusted type is its promotion's) */
    QualifiedType switched_enumeration;
    struct SwitchRecord {
        /* the adjusted type of the condition, none if unknown */
        FundamentalType type = FundamentalType::None;
        /* the condition's scoped enumeration type, if it has one */
        QualifiedType enumeration;
        JumpPoint point;
        size_t first_value = 0;
        bool has_default = false;
    };
    /* the function definition whose body is analysed */
    struct FunctionContext {
        /* the innermost try-block or handler of the analysis now (0 none) */
        uint32_t jump_region = 0;
        /* the innermost handler's region (0 none) */
        uint32_t jump_handler = 0;
        bool active = false;
        QualifiedType returns;
        /* [dcl.spec.auto]/3: the declared return type has a placeholder
           (declared_returns), and the type deduced from the first return
           statement replaced it in returns (deduced) */
        QualifiedType declared_returns;
        bool deducing = false, deduced = false;
        /* in a discarded substatement of an if constexpr, whose return
           statements deduce nothing */
        bool discarded = false;
        /* in an instantiation: the declarator named a template argument
           (argument_named), so a return statement's checks against the
           return type are argument-dependent */
        bool returns_argument_dependent = false;
        unsigned loops = 0, breakable = 0;
        OwnedArray<LabelRecord> labels;
        OwnedArray<LocalLabel> local_labels;
        OwnedArray<GotoRecord> gotos;
        /* [ext:gnu_labels_as_values] the computed gotos and the &&label
           expressions of the function */
        OwnedArray<GotoRecord> indirect_gotos;
        OwnedArray<GotoRecord> label_addresses;
        /* [stmt.dcl]/3: the variables whose initialization a jump shall
           not bypass, where each is declared */
        OwnedArray<JumpPoint> initialized;
        /* [ext:gnu_labels_as_values] the variables with a non-trivial
           destructor, where each is declared */
        OwnedArray<JumpPoint> destroyed;
        OwnedArray<SwitchRecord> switches;
        struct CaseRange {
            uint64_t lo = 0, hi = 0;
        };
        OwnedArray<CaseRange> case_values;
        /* a non-static member function's `this` ([class.this]): the
           variable lowering makes its first parameter */
        Optional<sema::Declared> this_entity;
        /* with this_entity and no function: the class whose
           complete-class context this is ([class.mem]/6: an aggregate's
           default member initializer, member_default_in_aggregate) */
        Optional<sema::Class> this_class;
        /* the function whose body it is */
        Optional<sema::Function> function;
        /* [dcl.fct.def.coroutine]/1: its body enclosed a co_await, co_yield
           or co_return (coroutine_start): the promise object and the
           coroutine handle h of [expr.await]/3; returned: a return
           statement seen ([stmt.return.coroutine]/1) */
        bool coroutine = false, returned = false;
        /* [ext:clang_vla] a variable length array declared in the body */
        bool variable_length = false;
        Optional<sema::Variable> promise, handle;
        /* the parameters' declared types ([dcl.fct.def.coroutine]/3-4:
           cv-qualified as declared) */
        OwnedArray<QualifiedType> parameter_types;
        /* in a handler of a constructor's function-try-block, where a
           return statement is ill-formed ([except.handle]/13) */
        bool constructor_handler = false;
    } function_state;
    /* the state of the enclosing function's analysis that a lambda's body
       changes, kept aside meanwhile (as class_definition does for a local
       class's member functions) */
    struct FunctionDeclarator {
        OwnedArray<ParameterMeaning> parameters;
        uint32_t empty_pack = 0;
        Qualifiers cv;
        RefQualifier ref = RefQualifier::None;
        bool explicit_object = false;
        ExceptionSpecification exceptions;
        bool member_declarator = false;
    };
    FunctionDeclarator save_function_declarator(bool clear = true)
    {
        FunctionDeclarator d;
        if (clear) {
            d.parameters = static_cast<OwnedArray<ParameterMeaning> &&>(
                function_parameters);
            function_parameters = OwnedArray<ParameterMeaning>();
        } else {
            for (const ParameterMeaning &p : function_parameters)
                d.parameters.append(p);
        }
        d.empty_pack = function_empty_pack;
        d.cv = function_cv;
        d.ref = function_ref;
        d.explicit_object = function_explicit_object;
        d.exceptions = function_exceptions;
        d.member_declarator = in_member_declarator;
        if (clear) {
            function_empty_pack = 0;
            function_explicit_object = false;
        }
        return d;
    }
    void restore_function_declarator(FunctionDeclarator &&d)
    {
        function_parameters =
            static_cast<OwnedArray<ParameterMeaning> &&>(d.parameters);
        function_empty_pack = d.empty_pack;
        function_cv = d.cv;
        function_ref = d.ref;
        function_explicit_object = d.explicit_object;
        function_exceptions = d.exceptions;
        in_member_declarator = d.member_declarator;
    }
    struct LambdaEnclosingState {
        FunctionContext function;
        OwnedArray<sema::Declared> block_variables;
        FunctionDeclarator declarator;
        EntityIndex scope = 0;
        Optional<sema::Declared> last_declared;
        Optional<sema::Variable> deducing_variable;
        SyntaxRef declaration = 0;
        TokenIndex claim_place = 0;
        sema::Scope claim_scope{sema::indexed, EntityIndex{}};
        QualifiedType declaration_deduced;
        bool placeholder_group = false, in_condition = false;
    };
    /* the invocations of constexpr functions analysed so far: an
       initializer that has one is the evaluator's to decide
       ([basic.start.static]/2) */
    uint32_t constexpr_calls = 0;

    /* ---- instantiation (sema/instantiation.cpp) ----
       An instantiation's result with its key and everything it read from
       outside itself, which is what a cache would check before reusing
       it.  Nothing is instantiated yet. */
    struct TemplateArgument {
        /* [temp.arg]/1: a type, a value (an integral one, of type type,
           sign- or zero-extended as expression_meaning keeps it; or in a
           template's own declaration a non-type template-parameter,
           template_entity, whose position value is) or a template */
        enum class KindT : uint8_t {
            Type,
            Value,
            /* [temp.arg.template]/1: a class template, its entity in
               value; in a template's own declaration a template
               template-parameter, template_entity (its position value) */
            TemplateName,
            /* [temp.variadic]/1's template parameter pack's argument: its
               count elements pack_arguments[value .. + count), the same
               elements always at the same place (make_pack) */
            Pack
        } kind = KindT::Type;
        QualifiedType type;
        uint64_t value = 0;
        Optional<sema::Declared> template_entity;
        uint32_t count = 0;
        bool operator==(const TemplateArgument &o) const
        {
            return kind == o.kind && type == o.type && value == o.value &&
                   template_entity == o.template_entity && count == o.count;
        }
    };
    struct InstantiationRecord {
        /* the key: the template and its arguments
           (template_arguments[first_argument .. + argument_count)) */
        Optional<sema::Declared> template_entity;
        uint32_t first_argument = 0, argument_count = 0;
        /* the specialization made ([temp.inst]) */
        EntityIndex specialization = 0;
        /* a function template's: the scope its template-parameters'
           names name the arguments in, whether its definition is
           instantiated, waits (pending_definitions) or is being
           analysed */
        Optional<sema::Scope> scope;
        /* ... and the declaration's own: where the definition renamed the
           template parameters ([temp.local]/1), a name of the definition
           (a member template's T beside the class's T) is not one the
           declaration's text sees; 0 where scope serves both */
        Optional<sema::Scope> declaration_scope;
        bool defined = false, pending = false, defining = false;
        /* (its definition waited after a use: [expr.const]/18's
           escalation found then is too late for the uses before) */
        bool deferred = false;
        /* a function template's: the declaration whose analysis first
           wanted its definition ([temp.point]; charge_requester) */
        SyntaxRef requested_by = 0;
        /* a function template's: its definition is wanted only by member
           bodies analysed quietly (quiet_member_bodies), no use of the
           specialization known: instantiated quietly too */
        bool quiet = false;
        /* the translation unit's declaration whose use first wanted the
           definition (want_definition), 0 if none */
        SyntaxRef wanted_by = 0;
        /* a class's: the partial or explicit specialization whose
           class-specifier defines it (function_templates' index plus one;
           0 the primary template's) and its parameters' arguments
           (template_arguments[first_deduced ..]) */
        uint32_t pattern = 0, first_deduced = 0;
        /* a function template's specialization declared by an explicit
           specialization ([temp.expl.spec]/1): never instantiated */
        bool explicit_specialization = false;
        /* a function template's specialization made only to compare its
           type with a declaration's ([temp.deduct.decl]/1), not a use of it:
           an explicit specialization or instantiation may still name it */
        bool probed = false;
        /* a function template's declaration whose substitution failed
           while a candidate was considered ([temp.deduct]/8) */
        bool substitution_failed = false;
        /* (that failure's stage, and whether an enable_if made it) */
        uint8_t failed_stage = 0;
        bool enable_if_failed = false;
        /* a function template's specialization whose definition is
           ill-formed for these arguments ([temp.inst]/1): clang marks it
           invalid, so a call of it is not a constant expression */
        bool body_ill_formed = false;
        /* a class's definition that failed ([temp.inst]/1): the first
           construct it could not analyse, for the uses that follow */
        bool has_failure = false;
        UnsupportedConstruct failure;
        /* ... and one that failed with every construct analysed: the class
           is ill-formed */
        bool class_ill_formed = false;
        /* ... the declaration whose analysis instantiated it then */
        SyntaxRef failed_in;
        /* a class named only as a member function's return type
           ([temp.inst]/2: no completely-defined type is needed there):
           declared, defined by complete_instantiation when a use needs it */
        bool lazy = false;
        /* named before its template was defined: the use that needs it
           complete defines it (complete_instantiation) */
        bool named_before_definition = false;
        /* ... and where it was named, for what its definition reports */
        SyntaxRef lazy_at = 0;
        /* a class only named (by a friend declaration, or where no
           complete type is needed): no pattern chosen */
        bool unmatched = false;
    };
    /* the template's name while a friend declaration names its
       specialization, else 0 */
    uint32_t naming_friend = 0;
    AnalysisResult choose_pattern(SyntaxRef at, uint32_t index);
    uint32_t
    explicit_specialization(TemplateRef class_template,
                            CheckedSpan<const TemplateArgument> arguments);
    bool aggregate_deduction(TemplateRef ct,
                             const OwnedArray<ExpressionMeaning> &arguments,
                             const OwnedArray<bool> &braced,
                             OwnedArray<TemplateArgument> &values,
                             OwnedArray<bool> &set);
    /* [over.match.class.deduct]/1.5: the aggregate deduction candidate's
       deduction, from the class template's elements' declared types */
    enum class AggregateDeduction : uint8_t { Deduced, Fails, Unknown };
    struct AggregateDeductionState {
        const OwnedArray<ExpressionMeaning> &arguments;
        const OwnedArray<bool> &braced;
        bool parenthesized = false;
        size_t next = 0;
        OwnedArray<TemplateArgument> &values;
        OwnedArray<bool> &set;
    };
    AggregateDeduction aggregate_candidate(SyntaxRef n, TemplateRef ct,
                                           sema::Scope parameter_scope,
                                           AggregateDeductionState &state);
    AggregateDeduction aggregate_element(QualifiedType t,
                                         AggregateDeductionState &state);
    AggregateDeduction converts_to_element(QualifiedType t,
                                           const ExpressionMeaning &argument);
    /* [temp.fct]/1: a function template: its entity (template_entity,
       whose type is the function type with the type parameters' types,
       type::Kind::template_parameter), the name hold_names bound for it,
       its template-declaration and function-definition, and its type
       parameters (typedef-names of those types, whose value is their
       position) template_parameter_entities[first_parameter ..
       + parameter_count); unusable when its name declares more than this
       template */
    struct FunctionTemplate {
        EntityIndex entity = 0, name = 0;
        Optional<sema::Class> friend_class;
        bool hidden_friend = false;
        /* declared with an enable_if condition that was not analysed */
        bool unanalysed_enable_if = false;
        /* a friend declaration (not a definition) in a class: not found by
           an ordinary lookup until a declaration at namespace scope
           redeclares it ([namespace.memdef]/3) */
        bool friend_declaration = false;
        /* defined by the friend declaration itself: one defined later in
           its namespace is lexically there, not in the class */
        bool friend_defined_in_class = false;
        SyntaxRef declaration = 0, definition = 0;
        /* a function template's function-definition or (declared, not
           yet defined: definition 0) simple-declaration, whose first two
           children are its decl-specifier-seq and declarator */
        SyntaxRef declarator = 0;
        uint32_t first_parameter = 0, parameter_count = 0;
        /* written function-parameter identifier names (into
           written_parameter_names), 0 for anonymous parameters */
        uint32_t first_written_param = 0, written_param_count = 0;
        /* the declaration's template parameters (index + 1, 0: none) when
           the definition renamed them ([temp.local]/1) */
        uint32_t declarator_first_parameter = 0;
        /* a member template defined outside a class template whose
           template-head renames the class's parameters: the first of
           them, and the class specialization (instantiations index plus
           one) whose arguments they name */
        uint32_t outer_first_parameter = 0, outer_instantiation = 0;
        bool unusable = false;
        /* a function template: the GNU attributes of its specializations'
           symbols (gnu_function_symbol_flags) and abi_tag */
        GnuFlags gnu_flags;
        uint32_t enable_if = 0;
        TokenIndex abi_tag = 0;
        /* a function template: its trailing parameters with a default
           argument ([dcl.fct.default]/1), its specializations' */
        uint32_t default_arguments = 0;
        /* a class template ([temp.class]): definition is its
           class-specifier */
        bool is_class = false;
        /* an alias template ([temp.alias]): definition is its
           alias-declaration */
        bool is_alias = false;
        /* a variable template ([temp.pre]/1): declarator is its
           simple-declaration */
        bool is_variable = false;
        /* a concept ([temp.concept]): definition is its
           constraint-expression */
        bool is_concept = false;
        /* a template template-parameter ([temp.param]/1): the class
           template its name stands for in the template's own
           declaration, never instantiated (a specialization of it is a
           dependent type, [temp.dep.type]/9); its entity's value is its
           position */
        bool is_parameter = false;
        /* a class template's partial ([temp.class.spec]) or explicit
           ([temp.expl.spec]) specialization: its primary template
           (function_templates' index plus one; no name of its own), the
           arguments its template-id gives
           (template_arguments[first_pattern .. + pattern_count), in terms
           of its own parameters) */
        TemplateRef primary;
        uint32_t first_pattern = 0, pattern_count = 0;
        /* a deduction guide ([temp.deduct.guide]/1) of a template-head: the
           class template it names (function_templates' index plus one);
           its declarator is the deduction-guide, its function type the
           guide's parameters returning the class template's
           specialization it names */
        TemplateRef guide_of;
        /* an implicit deduction guide ([over.match.class.deduct]/1.1) made
           from a constructor of the class template: its declarator is the
           constructor's parameters-and-qualifiers; explicit_guide: the
           constructor is explicit (or conditionally so);
           explicit_conditional: its explicit-specifier has a
           constant-expression ([dcl.fct.spec]/3), not evaluated here */
        bool implicit_guide = false, explicit_guide = false;
        bool explicit_conditional = false;
        /* ... of a constructor template */
        bool guide_of_template = false;
        /* the constructor's member-declaration (or template-declaration),
           whose requires-clauses are the guide's too */
        SyntaxRef guide_constructor;
        /* a class template declared (not defined) with alignas: its
           definition carries it too (checked) */
        bool alignas_declared = false;
        /* a class template whose implicit guides are made */
        bool guides_made = false;
        /* a member class template of a class template's implicit
           specialization, explicitly specialized for it ([temp.expl.spec]/16:
           template<> template<class U> struct A<int>::B {...};): its
           definition is that declaration's, not the pattern's */
        bool explicitly_specialized_member = false;
    };
    sema::Scope template_lexical_outer(const FunctionTemplate &ft) const;
    RecordTable<FunctionTemplate, TemplateRef> function_templates;
    OwnedArray<uint32_t> written_parameter_names;
    void
    record_written_parameter_names(FunctionTemplate &record,
                                   const OwnedArray<ParameterMeaning> &params)
    {
        record.first_written_param = written_parameter_names.size();
        record.written_param_count = params.size();
        for (const ParameterMeaning &p : params) {
            uint32_t id = 0;
            if (p.id)
                id = tokens.identifier(p.id);
            written_parameter_names.append(id);
        }
    }
    /* function_templates by the held entity (name) and by its identifier,
       instantiations by template_entity: made as they are asked for */
    mutable RecordChains templates_by_held, templates_by_identifier,
        instantiations_by_template;
    mutable RecordChains templates_by_entity, friends_by_function;
    /* instantiations by specialization: the records by the one they were
       made with, and a log of the specializations given to a record later
       (set_instantiation_specialization), by entity */
    struct LateSpecialization {
        Optional<sema::Declared> specialization;
        uint32_t index;
    };
    OwnedArray<LateSpecialization> late_specializations;
    mutable RecordChains instantiations_by_specialization,
        late_specializations_by_entity;
    void set_instantiation_specialization(uint32_t index, sema::Declared e)
    {
        instantiations.at_index(index).specialization = e;
        late_specializations.append({.specialization = e, .index = index});
    }
    /* the indexes of the instantiation records whose specialization is f,
       in order, each once */
    void instantiations_specializing(sema::Function f,
                                     OwnedArray<uint32_t> &out) const;
    const RecordChains &held_templates() const
    {
        templates_by_held.update(
            function_templates,
            [](const FunctionTemplate &t) { return t.name; });
        return templates_by_held;
    }
    const RecordChains &instantiations_of_templates() const
    {
        instantiations_by_template.update(
            instantiations, [](const InstantiationRecord &x) {
                return index_of(x.template_entity);
            });
        return instantiations_by_template;
    }
    /* the function type of an implicit guide specialization: the
       constructor's parameters returning the class specialization */
    bool guide_parameter_names_no_member(const FunctionTemplate &ft,
                                         const TemplateArgument *arguments);
    AnalysisResult implicit_guide_type(const FunctionTemplate &ft,
                                       const TemplateArgument *arguments,
                                       SyntaxRef at, QualifiedType &type);
    bool class_parameter_of_guide(QualifiedType t) const;
    FunctionTemplate new_template(uint32_t name, sema::Scope outer, SyntaxRef n,
                                  uint32_t index, uint32_t first,
                                  uint32_t count);
    void set_template_of_parameters(TemplateRef t, uint32_t first,
                                    uint32_t count);
    void hold_template_name(FunctionTemplate &record, uint32_t name,
                            sema::Scope outer);
    /* [temp.over]/1: "The complete set of candidate functions includes all
       the synthesized declarations and all of the non-template overloaded
       functions of the same name": the functions of a scope a function
       template's name, held, was bound to before the template */
    struct TemplateNameFunction {
        EntityIndex name = 0;
        sema::Function function;
    };
    OwnedArray<TemplateNameFunction> template_name_functions;
    /* [basic.scope.hiding]/2: a class or enumeration a using-declaration's
       variable or function hides in a scope, which a lookup that ignores
       non-type names finds (declared_in) */
    struct UsingHiddenType {
        sema::Scope scope;
        sema::Declared hidden;
        uint32_t name = 0;
        /* the scope's record before this one (a position + 1; 0 none) */
        uint32_t previous_in_scope = 0;
    };
    OwnedArray<UsingHiddenType> using_hidden_types;
    /* by the scope's index, the position + 1 of its latest record: a lookup
       walks the scope's own, not the translation unit's */
    OwnedArray<uint32_t> using_hidden_latest;
    /* [basic.scope.hiding]/2: the class or enumeration declared after the
       using-declaration's hider of its name in scope */
    void hide_type_by_using(sema::Scope scope, uint32_t name,
                            sema::Declared hidden);
    /* the using-declarations of class scopes that name an enumerator or, as a
       using-enum-declaration, an enumeration: a declaration's identity is
       not the names it introduced (using_declared_once) */
    struct UsingEnumeratorDeclaration {
        sema::Declared target;
        /* the scope's declaration before this one (a position + 1; 0 none) */
        uint32_t previous_in_scope = 0;
    };
    OwnedArray<UsingEnumeratorDeclaration> using_enumerator_declarations;
    /* by the scope's index, the position + 1 of its latest declaration: a
       class's are looked through, not the translation unit's */
    OwnedArray<uint32_t> using_enumerator_latest;
    Optional<sema::Declared> using_hidden_type_of(sema::Scope scope,
                                                  uint32_t name) const;
    AnalysisResult using_function_conflict(TokenIndex id, sema::Declared prior,
                                           sema::Scope scope, Entity::Kind kind,
                                           QualifiedType type);
    /* [basic.lookup.argdep]/3.2: the blocks (scope) that declare a function
       of a name (name, hidden unused) by a block-scope function declaration:
       its lookup set holds one, so argument-dependent lookup finds nothing */
    OwnedArray<UsingHiddenType> block_function_scopes;
    /* an initializer of a 128-bit integer type the evaluator finds
       constant with a value 64 bits do not hold: e keeps it (wide_value) */
    bool keep_wide_value(sema::Variable e, SemanticIndex node);
    void keep_long_double_value(sema::Variable e, const ConstantValue &v);
    /* per template-parameter: a type parameter's typedef-name of its
       template_parameter type, or a non-type parameter's entity (kind
       none, so that the template's own declarator cannot use its value;
       its type the parameter's); and its type-parameter or
       parameter-declaration, for its default template-argument */
    OwnedArray<Optional<sema::Declared>> template_parameter_entities;
    /* r's run of them: template_parameter_entities[r.first_parameter ..
       + r.parameter_count), checked */
    template <typename Record>
    auto template_parameters_of(const Record &r) const
    {
        return template_parameter_entities.run(r.first_parameter,
                                               r.parameter_count);
    }
    /* the slots of template_parameter_entities that hold an entity: a chain
       from the entity (slot plus one, 0 ends it), written only by
       set_template_parameter_entity */
    OwnedArray<uint32_t, EntityIndex> parameter_slot_of_entity;
    OwnedArray<uint32_t> parameter_slot_next;
    void set_template_parameter_entity(uint32_t slot, sema::Declared e)
    {
        if (template_parameter_entities[slot] == declared_or_none(e))
            return;
        template_parameter_entities[slot] = declared_or_none(e);
        while (parameter_slot_of_entity.size() <= e.index().index())
            parameter_slot_of_entity.append(0);
        while (parameter_slot_next.size() <= slot)
            parameter_slot_next.append(0);
        parameter_slot_next[slot] = parameter_slot_of_entity[e];
        parameter_slot_of_entity[e] = slot + 1;
    }
    uint32_t first_parameter_slot(EntityIndex e) const
    {
        if (e.index() < parameter_slot_of_entity.size())
            return parameter_slot_of_entity[e];
        return 0;
    }
    OwnedArray<SyntaxRef> template_parameter_nodes;
    /* per template-parameter: the first_parameter of the declaration whose
       parameter names its default template-argument uses (its own
       template's, or an earlier declaration's after a merge) */
    OwnedArray<uint32_t> template_parameter_default_names;
    /* [temp.param]/17: the template template-parameters bound to an
       argument: the parameter's name, the template it names and its entity, whose
       parameters' defaults complete a template-id naming the argument */
    struct BoundTemplateTemplate {
        uint32_t name = 0;
        Optional<sema::Declared> target;
        Optional<sema::Declared> parameter;
    };
    OwnedArray<BoundTemplateTemplate> bound_template_templates;
    /* ... by name; function_templates by primary (partial specializations) */
    mutable RecordChains bound_templates_by_name, templates_by_primary;
    void forget_template(size_t at);
    /* the instantiation whose specialization the declaration analysed
       now declares (its record's index plus one), and how deep
       instantiations nest ([temp.inst]/16) */
    uint32_t instantiating = 0;
    unsigned instantiation_depth = 0;
    /* [temp.inst]/17, [implimits]/2: instantiations nest at most 1024
       deep (clang's -ftemplate-depth), and not past the stack guard */
    bool instantiations_too_deep() const;
    /* how deep the substitution of function template signatures nests
       ([temp.inst]/17: a trailing-return-type naming the template again) */
    unsigned signature_depth = 0;
    /* how deep overloaded operators nest in their own candidates' analysis
       (a default template argument whose expression uses the operator:
       [temp.deduct]/7, [implimits] bounds it) */
    unsigned overloaded_operator_depth = 0;
    /* the last overloaded operator chose a candidate rewritten from an
       operator<=> ([over.match.oper]/8): clang's
       __builtin_*_synthesizes_from_spaceship */
    bool operator_from_three_way = false;
    /* the state enter_instantiation saves and leave_instantiation puts
       back */
    struct InstantiationContext {
        EntityIndex scope = 0, defining_class = 0, member_scope = 0;
        Optional<sema::Declared> last_declared;
        bool explicit_declaration_names = false;
        SyntaxRef declaration = 0;
        TokenIndex horizon = 0, callee = 0;
        uint32_t instantiating = 0, class_instantiating = 0,
                 variable_instantiating = 0;
        unsigned unevaluated = 0, unevaluated_operator = 0;
        /* (an instantiation inside a default argument records nothing
           for it: its uses are the specialization's) */
        unsigned default_argument_unevaluated = 0,
                 default_argument_substituting = 0;
        Access access = Access::Public;
        bool unrelated_access = false;
        bool in_condition = false, claimable = false, expanding = false;
        FunctionContext function;
        FunctionDeclarator declarator;
        size_t expressions_before = 0, uses_before = 0;
        bool argument_named = false;
        bool explicit_instantiating = false;
        /* the use's require_complete_class: not the instantiated body's */
        uint32_t require_complete = 0;
        /* the data member whose default initializer is analysed */
        Optional<sema::Field> initialized_member;
        Optional<sema::Function> dmi_enclosing_function;
        /* the declaration or deduction whose closures are kept */
        ClosureKey closure_reuse;
        bool skip_unneeded_member_body = false;
        uint32_t dependent_errors = 0, independent_errors = 0;
        /* the linkage-specification around the point of instantiation */
        bool c_language = false, linkage_without_braces = false,
             linkage_direct_specifiers = false;
    };
    void enter_instantiation(InstantiationContext &c, sema::Scope scope,
                             SyntaxRef declaration);
    void leave_instantiation(InstantiationContext &c);
    /* an unevaluated operand ([expr.prop]/1) or a default argument is
       analysed: a specialization named there needs no definition
       ([temp.inst]/5) */
    unsigned unevaluated = 0;
    /* an operand of sizeof, decltype or typeid is analysed: before C++20 no
       lambda-expression appears there */
    unsigned unevaluated_operator = 0;
    /* the conversion function templates (index << 32 | destination type)
       whose default template-arguments are being substituted for a
       conversion: deduce_conversion_templates */
    OwnedArray<uint64_t> defaulting_conversions;
    /* a static_assert's condition is analysed: its temporaries live only in
       the constant evaluation, nothing is lowered for them */
    unsigned constant_only = 0;
    /* the temporaries member_access let through for constant_only: an
       initializer lowered as written may not have any */
    unsigned constant_only_temporaries = 0;
    /* a candidate's declaration is instantiated ([temp.over]/1): an
       invalid type or expression in it is a deduction failure
       ([temp.deduct]/8), not an error (its diagnostics are taken back);
       definitions instantiated meanwhile are outside the immediate
       context, their failures counted */
    unsigned substituting = 0;
    /* of substituting, the overload candidates probing a list initialization,
       which is no template signature's substitution */
    unsigned overload_probes = 0;
    /* the part of a template's signature the last substitution failure
       was in (instantiate's stage) */
    uint8_t failed_stage = 0;
    /* an enable_if condition did not evaluate here: the failure is not
       one of the signature's types */
    bool enable_if_failed = false;
    bool collecting_candidates = false;
    /* [temp.res]/6, /8: the statement (or parameter) analysed in an
       instantiation has named a template argument (entity::argument_bound,
       a member of a class specialization found from its scope, this): an
       error there is argument-dependent, the instantiation's; one in a
       construct that names none is the template's own, which clang
       reports at the definition, with no note at the use.  The errors
       issued (not in a substitution, [temp.deduct]/8) of each kind */
    mutable bool argument_named = false;
    /* how many names lookup has found naming a template argument (as it
       sets argument_named): whether one construct's operands did */
    mutable uint32_t argument_names_found = 0;
    /* the simple-template-id analysed is a destructor's type-name, where
       the injected-class-name of the nominated class is a type
       ([class.dtor]/1), not a constructor name ([class.qual]/2) */
    bool in_destructor_name = false;
    /* [over.match.call]/1: the call (&f)(args) or (&C::f)(args), whose
       candidates are the overload set's that are no non-static member
       functions (whose address is a pointer to member) */
    SyntaxRef address_of_set_call;
    SyntaxElement address_of_overload_set(SyntaxElement e);
    /* [class.qual]/2: an elaborated-type-specifier's lookup ignores
       function names: struct C::C<T> names the class, not C's
       constructor (Elaborated); [impl.clang] so does typename
       C::template C<T>, with clang's extension warning (Typename) */
    enum class InjectedTemplateId : uint8_t {
        Constructor,
        Elaborated,
        Typename
    };
    InjectedTemplateId injected_template_id = InjectedTemplateId::Constructor;
    uint32_t dependent_errors = 0, independent_errors = 0;
    /* the references to deleted functions diagnosed, and the last one's */
    uint32_t deleted_references = 0;
    TokenIndex deleted_reference_at = 0;
    void count_error();
    /* [temp.inst]/4, [temp.point]: the use at declaration d instantiated a
       definition whose argument-dependent error makes it ill-formed */
    void use_ill_formed(SyntaxRef d);
    /* C++03: a class whose implicit default constructor's definition would
       be ill-formed ([class.ctor]/7 there), with its class-specifier: the
       error is the class's, where the constructor is used */
    struct Cxx03IllFormedDefault {
        sema::Class entity;
        SyntaxRef specifier;
        bool reported = false;
    };
    OwnedArray<Cxx03IllFormedDefault> cxx03_ill_formed_defaults;
    /* the same of the implicit copy constructor ([class.copy]/7 there: a
       subobject's copy constructor inaccessible or deleted) */
    OwnedArray<Cxx03IllFormedDefault> cxx03_ill_formed_copies;
    /* ... and of the implicit copy assignment operator */
    OwnedArray<Cxx03IllFormedDefault> cxx03_ill_formed_assignments;
    /* explicit instantiation definitions of a function template not
       defined yet where they are: ill-formed when it is not by the end of
       the unit ([temp.explicit]/(C++20 12), clang's "explicit
       instantiation of undefined function template") */
    struct UndefinedExplicitInstantiation {
        TemplateRef pattern;
        SyntaxRef node;
    };
    OwnedArray<UndefinedExplicitInstantiation>
        undefined_explicit_instantiations;
    /* ... of a member of a class template with no definition outside its
       class so far: the member's name (member_definition_written) */
    struct UndefinedExplicitMember {
        SyntaxRef node;
        TokenIndex name;
        EntityIndex pattern;
        bool variable = false;
    };
    OwnedArray<UndefinedExplicitMember> undefined_explicit_members;
    /* the class specializations an explicit instantiation found undefined */
    OwnedArray<sema::Class> undefined_class_instantiations;
    /* C++03: the classes whose virtual implicit destructor's definition was
       reported ill-formed at the class: its uses are not reported again */
    OwnedArray<sema::Class> cxx03_ill_formed_destructors;
    bool cxx03_copy_used(sema::Class c);
    bool cxx03_assignment_used(sema::Class c);
    /* the class's implicit default constructor used before C++11: its
       class-specifier ill-formed; false when c is none of those */
    bool cxx03_default_used(sema::Class c);

  public:
    /* [ext.clang] clang's C++ library builtins (Builtins.td's std::move,
       std::forward, ...): a call of one is the builtin's, whose definition
       is not instantiated.  resolving_calls counts the overload
       resolutions of calls under way (call): a specialization instantiated
       there is a called function's candidate, not a use of its name */
    bool cxx_library_builtin(sema::FunctionOrVariable f) const;

  private:
    uint32_t resolving_calls = 0;
    struct ResolvingCall {
        uint32_t &count;
        explicit ResolvingCall(uint32_t &c) : count(c)
        {
            count++;
        }
        ~ResolvingCall()
        {
            count--;
        }
    };
    /* whether a variable of type t declared naming a template argument is
       argument_bound: not one of pointer, array, function or
       pointer-to-member type, whose form, which clang checks at the
       definition (-p of a T*), is not the argument's */
    bool argument_bound_type(QualifiedType t) const;
    uint32_t definition_failures = 0;
    /* the specializations whose definitions wait for the end of the
       translation unit ([temp.point]/7) */
    OwnedArray<uint32_t> pending_definitions;
    /* the definition of instantiations[index]'s specialization */
    AnalysisResult instantiate_definition(SyntaxRef at, uint32_t index);
    AnalysisResult need_specialization_definition(SyntaxRef at,
                                                  sema::Function f);
    /* the definitions pending_definitions waits for */
    void instantiate_pending(bool at_end = true);
    /* before the end only a system header's templates: the program may not
       specialize what those call, so their point of instantiation is free;
       a project's may be followed by a specialization ([temp.point]/7) */
    bool instantiable_early(SyntaxRef declaration) const
    {
        if (all_instantiable_early)
            return true;
        return in_system_header(tree[declaration].first_token);
    }
    bool all_instantiable_early = false;
    /* the names argument-dependent lookup searched for early, each in its
       namespace, in order, and what each namespace had for it at the
       prefix's end */
    mutable OwnedArray<uint64_t> early_searched;
    OwnedArray<uint64_t> early_found;
    bool record_searches = false;
    /* what an early instantiation could not have seen and nothing below
       narrows: a partial specialization of a variable template or of a
       member template */
    bool later_partial_specialization = false;
    /* the class templates' partial specializations declared after the
       prefix (function_templates' indexes), and how many instantiation
       records there were when it ended */
    OwnedArray<uint32_t> later_class_specializations;
    uint32_t prefix_instantiations = 0;
    /* [temp.class.spec]/1: whether one of them could be the pattern of a
       specialization the prefix instantiated (true when unsure) */
    bool later_specialization_could_match(uint32_t partial) const;
    /* false only when a cannot have the form of pattern p */
    bool argument_could_match(const TemplateArgument &p,
                              const TemplateArgument &a) const;
    bool type_could_match(QualifiedType p, QualifiedType a) const;
    void note_search(sema::Scope scope, uint32_t name) const;
    uint64_t bound_signature(uint64_t key) const;
    /* a lazily named specialization (instantiation_record::lazy) defined
       now: a use that needs the class complete (a call's result, a member
       lookup, its size); nothing for any other class */
    /* [temp.inst]/2: member class c of a specialization being defined,
       from its definition outside the class template */
    void complete_member_class(sema::Class c);
    /* require_complete for a type trait's operand */
    void complete_for_trait(sema::Class c);
    /* [temp.class.spec.match]: the pattern of instantiation index chosen
       again, for a specialization declared since the class was named */
    AnalysisResult rematch_class_pattern(SyntaxRef at, uint32_t index);
    void complete_instantiation(sema::Class c);
    /* [temp.inst]/2: "unless a class template specialization has been
       explicitly instantiated or explicitly specialized, the class template
       specialization is implicitly instantiated when the specialization is
       referenced in a context that requires a completely-defined object
       type or when the completeness of the class type affects the semantics
       of the program" ([basic.def.odr]/12 lists the contexts): every place
       that reads a class's completeness, size, members, bases, constructors,
       destructor, conversion functions or vtable calls this first.  t's
       class (through cv and array element types) is defined now if it is a
       lazily declared specialization; whether the type is complete: a class
       with a layout or being defined, any other type (not tracked here).
       The entity overload is the same for a class c.  A reference into
       entity_table taken before the call may not be kept across it. */
    /* for the const queries that complete or analyse lazily (require_complete,
       the constraint and predefined-name queries): the one place the front
       end casts const away */
    SemanticAnalysis &lazy() const
    {
        /* const_cast: safe, no semantic_analysis is defined const
           (driver/compile.cpp makes the only one), so what a const query
           writes through this was never a const object */
        return const_cast<SemanticAnalysis &>(*this);
    }
    bool require_complete(QualifiedType t) const;
    bool require_complete(Optional<sema::Declared> c_declared) const;
    /* a class, or an array of one, that takes no bytes (entity::no_bytes),
       whose size_of_type of 0 does not say it is incomplete */
    bool no_bytes_type(QualifiedType t) const;
    /* in an instantiation, the template's first token: a namespace's
       name declared after it is not the template's to find
       (lookup_unqualified) */
    TokenIndex lookup_horizon = 0;
    /* A function that is not templated, analysed only when used
       (postponed_bodies): no instantiation context sees what is declared
       after it.  Holds only while lookup_horizon is the one it was set for,
       not under a template's or an unbounded one */
    struct SourceOrder {
        TokenIndex horizon;
        TokenIndex end; /* of the declaration, a class with its friends */
    };
    SourceOrder source_order;
    SourceOrder source_order_here() const
    {
        return {.horizon = lookup_horizon,
                .end = current_declaration.end_token()};
    }
    bool declared_after_source_order(sema::Function e) const;
    /* the lookup_horizon of a template's declaration: its first token,
       but not 0, which means no horizon: a template that opens the
       translation unit ends after its second token, the first namespace-
       scope declaration after it begins later ([temp.res]/10) */
    static TokenIndex horizon_of(SyntaxRef declaration)
    {
        TokenIndex first = declaration.first_token();
        if (!first)
            return TokenIndex(1u);
        return first;
    }
    /* an alias template's defining-type-id analysed again with a use's
       arguments: [basic.scope.pdecl] an alias-declaration's locus is after
       it, so the alias, and a member that its class declares after it,
       are not found from the type-id */
    struct AliasLocus {
        Optional<sema::Scope> scope; /* the template arguments' scope */
        Optional<sema::Scope> owner; /* the scope that declares the alias */
        TokenIndex first = 0;        /* the alias template's first token */
    };
    AliasLocus substituted_alias;
    /* [impl.clang] what clang mangles of an alias template's
       specialization of dependent arguments whose type is not dependent:
       the template-id its defining-type-id is, with the value arguments
       that name the alias's own parameters kept as expressions
       (Impl<sizeof...(R) != 0> stays one; Impl<N> is the argument).  Set
       while alias_template_specialization substitutes the alias a second
       time for that form (alias_mangled_expansions): the template-id, and
       the alias's parameters (function_templates' first_parameter,
       parameter_count) */
    struct KeptAliasArguments {
        SyntaxRef template_id;
        uint32_t first_parameter = 0, parameter_count = 0;
    };
    KeptAliasArguments alias_arguments_kept;
    /* whether written, an argument of alias_arguments_kept's template-id,
       is kept as an expression (alias_template_specialization) */
    bool alias_argument_kept(SyntaxElement written);
    bool alias_keeps_arguments(const KeptAliasArguments &k);
    bool kept_alias_argument(const KeptAliasArguments &k, SyntaxElement a);
    /* the alias template specializations (dependent_specialization) whose
       alias_expansion clang mangles with arguments kept: that form */
    struct AliasMangledExpansion {
        Optional<sema::Declared> specialization;
        QualifiedType type;
    };
    OwnedArray<AliasMangledExpansion> alias_mangled_expansions;
    void set_alias_mangled_expansion(sema::Declared e_declared,
                                     QualifiedType t);

  public:
    /* ... of the specialization e, none if it is its alias_expansion */
    QualifiedType alias_mangled_expansion_of(Optional<sema::Declared> e) const;

  private:
    TokenIndex declaring_token(sema::Declared e) const;
    /* a type and a name as a diagnostic writes them */
    void spell_type_name(QualifiedType t, OwnedBuffer &out);
    void spell_name(uint32_t name, OwnedBuffer &out);
    /* the function template (member: member function template) whose name
       the held entity is, plus one */
    TemplateRef function_template_of(Optional<sema::Declared> held_declared,
                                     bool member = false) const;
    /* the class template the entity names (its held name, or one of its
       specializations as its injected-class-name), plus one */
    TemplateRef class_template_of(Optional<sema::Declared> e_declared) const;
    bool undefined_specialization(sema::Class c) const;
    /* the alias template the held name e is, plus one */
    TemplateRef alias_template_of(Optional<sema::Declared> e_declared) const;
    /* [over.match.class.deduct]/3: the class template whose deduction an
       alias template's name stands for when the alias is `template<P...>
       using A = C<P...>` (a defining-type-id naming a class template with
       the alias's own parameters, in order): its class template, else the
       class template e names; plus one, 0 if neither */
    TemplateRef
    class_template_for_deduction(Optional<sema::Declared> e_declared);
    /* class_template_for_deduction named an alias template: the deduction
       that follows has no aggregate deduction candidate ([over.match.class.
       deduct]/1.4 is for a class template, not an alias) */
    bool deduction_through_alias = false;
    TemplateRef forwarded_class_template(TemplateRef alias);
    /* the alias template named by the deduction that class_template_for_
       deduction started when the alias is more than a forward of its class
       template (template<class T> using AA = A<T, T{}>): the deduction's
       class template arguments give the alias's parameters
       ([over.match.class.deduct]/3), and the alias's specialization is the
       type; 0 for none */
    TemplateRef deduction_alias = 0;
    /* the class template an alias template's defining-type-id names with
       arguments written: written, whether each is just the alias's own
       parameter in order (identity) */
    TemplateRef alias_target(TemplateRef alias,
                             OwnedArray<SyntaxElement> &written,
                             bool &identity);
    /* the alias's arguments that the class template's deduced values give,
       by the parameters its defining-type-id names alone; false when one
       is left without */
    /* the specialization of alias that the deduced class template
       arguments give, as the class c it names */
    AnalysisResult alias_deduced_class(
        SyntaxRef n, TemplateRef class_template, TemplateRef alias,
        const OwnedArray<TemplateArgument> &values, const OwnedArray<bool> &set,
        Optional<sema::Declared> &c);
    bool alias_deduced_arguments(TemplateRef alias,
                                 const OwnedArray<TemplateArgument> &values,
                                 const OwnedArray<bool> &set,
                                 OwnedArray<TemplateArgument> &arguments);
    TemplateRef template_of_form(Optional<sema::Declared> e_declared,
                                 bool FunctionTemplate::*form) const;
    bool template_id_name(SyntaxRef id, LookupResult &x,
                          Optional<sema::Declared> &named,
                          Optional<sema::Scope> qualifier = {}) const;
    /* [temp.alias]/1: an alias template defined at namespace scope, or a
       member of a class, with the access in force there ([class.access]/1) */
    AnalysisResult alias_template_definition(SyntaxRef n,
                                             AliasDeclaration alias,
                                             Access access = Access::Public);
    /* [temp.alias]/2: the type a simple-template-id naming the alias
       template at denotes */
    /* [ext:clang_builtin_templates] __builtin_common_type<Template,
       TypeIdentity, Empty, T...> (type-traits.cpp) */
    bool is_builtin_common_type(uint32_t name) const;
    AnalysisResult builtin_common_type(SyntaxRef id, TypeIndex &type);
    /* __type_pack_element<N, T...> */
    /* the simple-template-id __builtin_dedup_pack<T...> a pack
       expansion's pattern is, or an empty element */
    SyntaxElement dedup_pack_pattern(SyntaxElement x) const;
    bool is_builtin_dedup_pack(uint32_t name) const;
    TemplateArgument dependent_pack_element(SyntaxElement pattern);
    /* the structured type of a pack expansion's pattern (Tail& of Tail&...),
       analysed with the pack named as the parameter it is, kept beside the
       written type that dependent_pack_element returns: what deduction
       steps through (deduce_pack_argument) */
    struct PackPatternType {
        EntityIndex written;
        QualifiedType structured;
    };
    OwnedArray<PackPatternType> pack_pattern_types;
    /* the written patterns of pack expansions that name a member of a
       dependent type (typename N::value_type): a non-deduced context */
    OwnedArray<sema::Declared> non_deduced_pack_patterns;
    QualifiedType
    structured_pack_pattern(sema::Declared written_declared) const;
    /* its types, each once, in the order first written; or dependent */
    AnalysisResult dedup_pack_types(SyntaxRef id,
                                    OwnedArray<QualifiedType> &types,
                                    bool &dependent);
    AnalysisResult builtin_type_pack_element(SyntaxRef id, TypeIndex &type,
                                             Optional<Qualifiers &> cv = {});
    /* __make_integer_seq<B, T, N> */
    QualifiedType expansion_of_own_pack(SyntaxRef a);
    bool is_builtin_make_integer_seq(uint32_t name) const;
    AnalysisResult builtin_make_integer_seq(SyntaxRef id, TypeIndex &type);
    AnalysisResult
    builtin_template_arguments(SyntaxRef id, OwnedArray<SyntaxElement> &written,
                               OwnedArray<bool> &expansion);
    AnalysisResult
    builtin_template_types(SyntaxRef id,
                           const OwnedArray<SyntaxElement> &written,
                           const OwnedArray<bool> &expansion, size_t from,
                           OwnedArray<QualifiedType> &types, bool &dependent);
    enum class CommonFound : uint8_t { None, Found };
    AnalysisResult common_type_of(SyntaxRef id, sema::Declared base,
                                  const QualifiedType *types, uint32_t count,
                                  CommonFound &found, QualifiedType &out);
    AnalysisResult common_type_pair(SyntaxRef id, sema::Declared base,
                                    QualifiedType a, QualifiedType b,
                                    CommonFound &found, QualifiedType &out);
    AnalysisResult common_conditional(SyntaxRef id, QualifiedType a,
                                      QualifiedType b, CommonFound &found,
                                      QualifiedType &out);
    AnalysisResult template_with_types(SyntaxRef id, sema::Declared named,
                                       const QualifiedType *types,
                                       uint32_t count, TypeIndex &type);
    QualifiedType decayed(QualifiedType t);
    AnalysisResult changed_signedness(SyntaxRef n, QualifiedType t,
                                      bool to_signed, QualifiedType &type);
    TypeIndex
    dependent_specialization(sema::TemplateName t,
                             const OwnedArray<TemplateArgument> &arguments);
    bool mixed_pack_alias(TemplateRef at,
                          const OwnedArray<TemplateArgument> &arguments,
                          uint32_t mixed, TypeIndex &type);
    AnalysisResult
    alias_template_specialization(SyntaxRef id, TemplateRef at,
                                  const OwnedArray<TemplateArgument> &arguments,
                                  TypeIndex &type,
                                  Optional<Qualifiers &> cv = {});
    AnalysisResult alias_template_type(SyntaxRef id, TemplateRef at,
                                       TypeIndex &type,
                                       Optional<Qualifiers &> cv = {});
    /* [temp.names]/3 (a template-id with all its arguments defaulted is
       written without them where a type-name is expected, clang): the type
       the held name named is, an alias template whose parameters all have
       defaults (no pack: a class template argument deduction's); false when
       it names none such */
    bool alias_template_defaulted(SyntaxRef at, sema::Declared named,
                                  TypeIndex &type, AnalysisResult &result);
    SyntaxRef variable_specialization_id(SyntaxRef d,
                                         bool references = false) const;
    /* a declarator-id, from under its pointer operators and array bounds */
    /* (references too for an explicit instantiation, which has no
       initializer to require) */
    static SyntaxRef declarator_id_under_pointers(SyntaxRef d,
                                                  bool references = false);
    /* an explicit specialization's or instantiation's declarator-id whose
       template-name only a declaration not analysed declares: refused with
       that declaration as the cause; WellFormed otherwise */
    AnalysisResult held_specialization_name(SyntaxRef n, SyntaxRef declarator,
                                            const char *rule);
    SyntaxRef qualified_variable_specialization_id(
        SyntaxRef d, Optional<sema::Scope> &qualifier, bool references = false,
        bool instantiation = false);
    /* the last qualified_variable_specialization_id found a variable
       template whose namespace the current scope does not enclose */
    bool variable_specialization_misplaced = false;
    /* a partial specialization equivalent to another: the template not
       used */
    uint32_t equivalent_partial_specializations(uint32_t added);
    AnalysisResult
    variable_partial_specialization(SyntaxRef n, SyntaxRef declaration,
                                    SyntaxRef id,
                                    Optional<sema::Scope> qualifier);
    AnalysisResult variable_specialization(SyntaxRef n, SyntaxRef inner,
                                           SyntaxRef id,
                                           Optional<sema::Scope> qualifier);
    /* [temp.concept]: a concept-definition; the concept the held name e
       is, plus one; [temp.names]/8: a concept-id's value */
    AnalysisResult concept_definition(SyntaxRef n,
                                      ConceptDefinition definition);
    TemplateRef concept_of(Optional<sema::Declared> e_declared) const;
    AnalysisResult requires_expression(RequiresExpression n,
                                       ExpressionMeaning &m);
    AnalysisResult requirement_satisfied(SyntaxElement r, bool &satisfied);
    AnalysisResult type_constraint_satisfied(SyntaxElement q, QualifiedType u,
                                             bool &satisfied);
    AnalysisResult concept_id(SyntaxRef n, TemplateRef ct,
                              ExpressionMeaning &m);
    /* [temp.constr.constr]: whether constraint-expression e is satisfied,
       the template parameters bound in scope */
    AnalysisResult constraint_satisfied(SyntaxElement e, sema::Scope scope,
                                        TokenIndex horizon, bool &satisfied);
    /* the variable template the held name e is, plus one */
    TemplateRef variable_template_of(Optional<sema::Declared> e_declared) const;
    /* [temp.pre]/1: a variable template defined at namespace scope */
    AnalysisResult variable_template_definition(SyntaxRef n,
                                                SyntaxRef declaration);
    /* [temp.inst]/7: a simple-template-id naming a variable template's
       specialization, as an id-expression */
    AnalysisResult variable_template_id(SyntaxRef n, ExpressionMeaning &m);
    /* [temp.explicit]/1: template T name<args>; for a variable template */
    bool member_variable_template_defined(TemplateRef vt) const;
    AnalysisResult
    variable_explicit_instantiation(SyntaxRef n, SyntaxRef d, uint32_t lead,
                                    SyntaxRef id, bool extern_,
                                    Optional<sema::Scope> qualifier = {});
    AnalysisResult variable_template_id_of(SyntaxRef n, TemplateRef vt,
                                           ExpressionMeaning &m);
    AnalysisResult function_template_id_value(SyntaxRef n, TemplateRef ft,
                                              ExpressionMeaning &m);
    /* ... the specialization, instantiated (or found) */
    AnalysisResult instantiate_variable(SyntaxRef at, TemplateRef vt,
                                        const TemplateArgument *arguments,
                                        uint32_t count,
                                        Optional<sema::Declared> &e);
    /* ... its definition, for the instantiation numbered NUMBER */
    AnalysisResult define_variable_instantiation(SyntaxRef at,
                                                 FunctionTemplate definition,
                                                 uint32_t number,
                                                 Optional<sema::Declared> &e,
                                                 bool partial = false);
    /* the instantiation whose variable the declaration analysed now
       declares (its record's index plus one) */
    uint32_t variable_instantiating = 0;
    /* the declaration analysed now is an explicit specialization of a static
       data member without an initializer, a declaration ([temp.expl.spec]/14) */
    bool specialization_declares_member = false;
    /* declare()'s part for it */
    AnalysisResult
    declare_variable_specialization(SyntaxRef declaration, QualifiedType type,
                                    const Specified &s, bool initialized,
                                    Optional<sema::Declared> &declared_entity);
    /* [temp.pre]/1: a template-head's parameters */
    AnalysisResult template_head_parameters(SyntaxRef n,
                                            OwnedArray<SyntaxRef> &parameters,
                                            bool packs = false,
                                            bool constrained = false,
                                            bool pack_anywhere = false,
                                            bool type_constraints = false);
    SyntaxElement head_constraint(SyntaxRef n) const;
    static SyntaxElement member_requires_clause(SyntaxElement declaration);
    SyntaxElement trailing_constraint(SyntaxRef n) const;
    /* [dcl.fct]/22: the decl-specifier-seqs of the parameters of the
       function that declaration (a template-declaration's or a
       function-definition) declares with a generic parameter type
       placeholder, each an invented type template-parameter, appended to
       parameters (a parameter pack's is a pack: invented_pack) */
    bool generic_placeholder(SyntaxRef seq) const;
    /* whether the invented template-parameter of seq is a pack */
    bool invented_pack(SyntaxRef seq) const;
    mutable OwnedArray<uint32_t> invented_packs;
    bool abbreviated_parameters(SyntaxRef declaration,
                                OwnedArray<SyntaxRef> &parameters) const;
    bool abbreviated_clause(SyntaxElement list,
                            OwnedArray<SyntaxRef> &parameters) const;
    /* [dcl.fct]/22 and a template-parameter-list's rules for the
       template-parameters (a template-head's or a lambda's) */
    /* whether a non-type template-parameter's type names anything */
    bool names_identifier(SyntaxRef p) const;
    AnalysisResult validate_template_parameters(
        SyntaxRef n, const OwnedArray<SyntaxRef> &parameters, bool packs,
        bool pack_anywhere, bool type_constraints);
    /* whether a function-definition declares an abbreviated function
       template ([dcl.fct]/18) */
    bool abbreviated_function(SyntaxRef definition) const
    {
        OwnedArray<SyntaxRef> parameters;
        return !abbreviated_parameters(definition, parameters) ||
               !parameters.empty();
    }
    /* the name of the invented template-parameter of seq, auto:N, which no
       identifier is spelled as */
    uint32_t invented_parameter_name(SyntaxRef seq) const;
    /* the type a parameter's placeholder denotes: its invented
       template-parameter's, or the argument of one bound in scope */
    bool invented_parameter_type(SyntaxRef seq, QualifiedType &type) const;
    /* [temp.constr.atomic]/3: the satisfaction of a concept-id, once per
       concept and arguments (a later different result would be ill-formed,
       no diagnostic required; clang keeps the first, as here).  Its
       arguments are satisfaction_arguments[first .. + count) */
    struct Satisfaction {
        TemplateRef concept_template;
        uint32_t first = 0, count = 0;
        bool satisfied = false;
    };
    OwnedArray<Satisfaction> satisfactions;
    OwnedArray<TemplateArgument> satisfaction_arguments;
    TemplateRef
    template_record(Optional<sema::TemplateName> t_template_name) const;
    AnalysisResult
    concept_satisfied(SyntaxRef at, TemplateRef ct,
                      const OwnedArray<TemplateArgument> &arguments,
                      bool &satisfied);
    bool same_constraints(SyntaxRef a, SyntaxRef b);
    /* [temp.pre]/1: whether a template-head has a requires-clause or a
       type-constraint */
    bool head_has_constraint(SyntaxRef n) const;
    bool template_head_constrained(SyntaxRef n);
    bool argument_is_parameter(const TemplateArgument &a,
                               sema::Declared pe_declared) const;
    bool primary_arguments(SyntaxRef n, SyntaxRef primary,
                           const OwnedArray<TemplateArgument> &arguments,
                           uint32_t first, size_t count);
    bool permuted_arguments(SyntaxRef n,
                            const OwnedArray<TemplateArgument> &arguments,
                            uint32_t first, size_t count);
    bool dependent_arguments(const OwnedArray<TemplateArgument> &a) const;
    bool same_token_spelling(TokenIndex a, TokenIndex b);
    bool same_alias(const FunctionTemplate &prior,
                    const OwnedArray<SyntaxRef> &parameters, SyntaxRef n,
                    SyntaxRef alias);
    bool same_tokens(SyntaxRef a, SyntaxRef b);
    bool writes_lambda(SyntaxRef d);
    bool template_parameters_renamed(SyntaxRef a, SyntaxRef b);
    /* whether two declarations of a variable template spell their type
       (decl-specifiers but extern, declarator up to the name) alike */
    bool declared_type_text_matches(SyntaxRef a, SyntaxRef b);
    /* how a variable template's declaration d writes its type before a
       plain name: one of its own template parameters (first, count) alone,
       simple type keywords alone, or otherwise */
    enum class WrittenVariableType : uint8_t { Other, Parameter, Keywords };
    WrittenVariableType written_variable_type(SyntaxRef d, uint32_t first,
                                              uint32_t count);
    size_t parameter_named_by(TokenIndex t,
                              const OwnedArray<SyntaxRef> &parameters) const;
    bool same_constraint_tokens(SyntaxRef a, SyntaxRef b,
                                const OwnedArray<SyntaxRef> &pa,
                                const OwnedArray<SyntaxRef> &pb);
    /* [temp.names]/7: whether the arguments deduced for U in each parameter
       type TT<U> satisfy the constraints of the template template-parameter
       TT's own parameters */
    AnalysisResult template_template_constraints_satisfied(
        TemplateRef function_template,
        const OwnedArray<TemplateArgument> &values, uint32_t specified,
        bool &satisfied);
    /* [temp.deduct]/5: whether the function template's constraints are
       satisfied by the arguments deduced */
    AnalysisResult
    template_constraints_satisfied(TemplateRef function_template,
                                   const OwnedArray<TemplateArgument> &values,
                                   bool &satisfied);
    /* [temp.param]/1's template-parameter, as written: a type-parameter
       (a template template-parameter's with its template-head) or a
       parameter-declaration, its ellipsis, identifier and default
       template-argument; false for a form with no rules here (a
       type-constraint) */
    struct TemplateParameterParts {
        bool type = false, template_template = false, pack = false;
        bool named = false, has_default = false, has_declarator = false;
        TokenIndex id = 0;
        /* a type-parameter's type-constraint ([temp.param]/1), or 0 */
        SyntaxRef constraint = 0;
        SyntaxRef head = 0;
        SyntaxElement default_argument, declarator;
    };
    bool property_accessors(SyntaxRef a) const;
    /* [ext:microsoft_declspec] a property's accessors' names, get= and
       put= (0 for one not given) */
    struct MsPropertyAccessors {
        EntityIndex property;
        uint32_t get = 0, put = 0;
    };
    OwnedArray<MsPropertyAccessors> ms_properties;
    /* [ext.clang] function multiversioning (target_version) */
    bool function_version(SyntaxRef declaration, OwnedBuffer &version) const;
    bool another_function_version(sema::Function f, SyntaxRef declaration);
    bool plain_function_version(SyntaxRef declaration, TokenIndex id,
                                const OwnedBuffer &version, const Specified &s,
                                bool definition) const;
    Optional<sema::Function> property_accessor(sema::Class c, uint32_t name);
    AnalysisResult property_use(SyntaxElement name, sema::Declared property,
                                ExpressionMeaning &m);
    /* the assignment or increment whose operand is analysed now, while a
       property there may stand for the whole expression (the put= call);
       cleared by that use */
    struct PropertyWrite {
        SyntaxRef expression;
        SyntaxElement operand, right;
        PreprocessingOpOrPunc op = PreprocessingOpOrPunc::Equal;
        bool postfix = false;
    };
    PropertyWrite property_write;
    /* that operand, once it stands for the put= call: no claim; and a
       postfix increment's, whose value clang has as the old one */
    SyntaxElement property_put_left, property_put_whole;
    [[gnu::noinline]] AnalysisResult
    held_property(SyntaxRef declaration, sema::Class c, TokenIndex id);
    bool template_parameter_form(SyntaxRef parameter,
                                 TemplateParameterParts &out) const;
    bool template_parameter_form_of(SyntaxRef parameter,
                                    TemplateParameterParts &out) const;
    /* template_parameter_form's answers by node (the syntax tree does not
       change under a node): open addressing, node index plus one, 0 empty */
    struct TemplateParameterForm {
        uint32_t node = 0;
        bool well_formed = false;
        TemplateParameterParts parts;
    };
    mutable OwnedArray<TemplateParameterForm> template_parameter_forms;
    mutable uint32_t template_parameter_forms_used = 0;
    uint32_t parameter_position_named(TokenIndex at, uint32_t first,
                                      uint32_t count) const;
    bool same_dependent_parameter_type(SyntaxRef a, SyntaxRef b, uint32_t first,
                                       uint32_t other_first, uint32_t count);
    bool template_parameter_has_default(SyntaxRef parameter) const
    {
        TemplateParameterParts x;
        return template_parameter_form(parameter, x) && x.has_default;
    }
    /* the type-parameters and parameter-declarations of a template-head */
    bool template_head_list(SyntaxRef head,
                            OwnedArray<SyntaxRef> &parameters) const;
    /* [temp.param]: the parameters' entities in scope, for the template
       function_templates[index] will be; reserved is a name they shall not
       have ([temp.local]/6) */
    bool is_template_template_parameter(sema::Declared e) const;
    AnalysisResult template_template_record(SyntaxRef n, SyntaxRef parameter,
                                            sema::TemplateName e,
                                            sema::Scope scope);
    AnalysisResult declare_template_parameters(
        SyntaxRef n, const OwnedArray<SyntaxRef> &parameters, sema::Scope scope,
        uint32_t &index, uint32_t reserved);
    AnalysisResult template_parameter_scope(
        SyntaxRef n, const OwnedArray<SyntaxRef> &parameters, sema::Scope outer,
        uint32_t reserved, uint32_t &index, sema::Scope &scope,
        uint32_t &first);
    SyntaxRef sole_decl_specifier(SyntaxRef declaration) const;
    bool expansion_list(SyntaxRef list, OwnedArray<SyntaxElement> &written,
                        OwnedArray<bool> &expansion) const;
    bool
    default_missing_after_one(const OwnedArray<SyntaxRef> &parameters) const;
    AnalysisResult
    template_id_arguments_in(SyntaxRef id, TemplateRef ct, sema::Scope scope,
                             OwnedArray<TemplateArgument> &arguments);
    /* [temp.arg]: the written argument for the template's parameter at
       position, given the arguments before it */
    AnalysisResult
    template_argument_for(SyntaxRef at, TemplateRef template_index,
                          uint32_t position, SyntaxElement written,
                          const TemplateArgument *before, TemplateArgument &out,
                          uint32_t pack_element = 0);
    /* [temp.param]/4: a non-type parameter's dependent type
       (typename enable_if<B, int>::type) with the arguments before it */
    sema::DependentValue dependent_value_entity(SyntaxElement written);
    /* those with a structure (expression_structure, their name), chained by
       it */
    OwnedArray<sema::Declared> dependent_values;
    RecordChains dependent_values_by_structure;
    bool dependent_value_rebound(sema::Declared e_declared) const;
    bool distinct_dependent_structures(sema::Declared e_declared,
                                       sema::Declared f_declared);
    uint32_t type_structure(QualifiedType t);
    AnalysisResult substituted_parameter_type(TemplateRef template_index,
                                              uint32_t position,
                                              const TemplateArgument *before,
                                              QualifiedType &type,
                                              uint32_t pack_element = 0);
    /* [temp.param]/6: a non-type template-parameter's type with rules
       here; one whose arguments are addresses */
    bool class_parameter_before_cxx20(QualifiedType t) const;
    bool structural_parameter_type(QualifiedType t) const;
    /* template-parameter-object.cpp: a class type's, its members' */
    bool structural_class(sema::Class c) const;
    bool structural_member_type(QualifiedType t) const;
    Optional<sema::Declared> named_parameter_object(SyntaxElement written,
                                                    QualifiedType type);
    AnalysisResult class_argument(SyntaxRef at, QualifiedType to,
                                  SyntaxElement written, TemplateArgument &out);
    SemanticIndex parameter_object_node(const ConstantEvaluation &state,
                                        QualifiedType type,
                                        const ConstantValue &v, TokenIndex at);
    bool equivalent_object_values(SemanticIndex a, SemanticIndex b) const;
    Optional<sema::Variable> template_parameter_object(QualifiedType type,
                                                       SemanticIndex node);
    bool names_internal_object(SemanticIndex node) const;
    /* why a non-type template-parameter is refused: the type's kind or the
       decl-specifier, for a refusal's detail */
    const char *parameter_refusal_reason(QualifiedType t,
                                         const Specified &sp) const;
    /* [temp.param]/4: the position of the earlier type parameter of the
       same template-parameter-list that is t, UINT32_MAX if none */
    uint32_t own_type_parameter_position(QualifiedType t, sema::Scope scope,
                                         uint32_t first) const;
    bool address_parameter_type(QualifiedType t) const;
    Entity::Kind value_argument_entity_kind(QualifiedType t) const;
    AnalysisResult member_pointer_argument(SyntaxRef at, QualifiedType to,
                                           SyntaxElement written,
                                           TemplateArgument &out);
    /* [temp.arg.nontype]/3: an argument for one of those */
    AnalysisResult address_argument(SyntaxRef at, QualifiedType to,
                                    SyntaxElement written,
                                    TemplateArgument &out);
    /* [temp.arg.template]: the argument for template template-parameter
       parameter */
    AnalysisResult not_a_template_name(SyntaxRef at);
    AnalysisResult
    template_template_argument(SyntaxRef at, sema::TemplateName parameter,
                               SyntaxElement written, TemplateArgument &out,
                               TemplateRef outer, uint32_t position,
                               const TemplateArgument *before);
    /* [temp.arg.template]/3: the argument template's non-type parameters
       accept the values of the template template-parameter's, whose types
       the earlier arguments of outer substitute; narrowing: an integral
       value of the template-parameter's is not one of the argument's */
    enum class RelaxedMatch : uint8_t { Matches, Fails, Unknown };
    RelaxedMatch relaxed_template_match(const FunctionTemplate &wanted,
                                        const FunctionTemplate &given,
                                        SyntaxRef &mismatch);
    bool template_parameters_accept(const FunctionTemplate &wanted,
                                    const FunctionTemplate &given,
                                    TemplateRef outer, uint32_t position,
                                    const TemplateArgument *before,
                                    SyntaxRef &narrowed);
    /* [temp.arg]/4, [temp.param]/12: the arguments not given (set[i]
       false) from the parameters' default template-arguments */
    AnalysisResult
    default_template_arguments(SyntaxRef at, TemplateRef template_index,
                               OwnedArray<TemplateArgument> &arguments,
                               const OwnedArray<bool> &set);
    /* ... substituted in a deduction: one ill-formed fails it */
    AnalysisResult
    empty_pack_types_substitute(TemplateRef function_template,
                                const OwnedArray<TemplateArgument> &values,
                                const OwnedArray<bool> &set, bool &failed);
    AnalysisResult substituted_default_template_arguments(
        SyntaxRef at, TemplateRef function_template,
        OwnedArray<TemplateArgument> &values, const OwnedArray<bool> &set,
        bool &failed);
    /* [temp.arg.template]/1: the name of the class or alias template a
       template_name argument gives, or none */
    Optional<sema::Declared>
    template_name_of_argument(const TemplateArgument &a) const;
    /* a template-parameter's name in scope, as the argument: a
       typedef-name of the type, or a constant of the value */
    void bind_template_argument(sema::Scope scope, sema::Declared parameter,
                                const TemplateArgument &a);
    /*
     * A scope in outer that binds the count template-parameters from
     * template_parameter_entities[first] to arguments, for analysing a part
     * of a template again (an alias's type-id, a constraint, a default
     * template-argument).  One scope for the same names, arguments and outer,
     * made the first time: most substitutions repeat an earlier one, and the
     * bindings of each were most of a translation unit's entities.  What a
     * specialization keeps as its own is not one of these.  forwarded[i], if
     * not 0, is what parameter i's name is bound to instead.
     */
    sema::Scope
    argument_scope(uint32_t first, uint32_t count,
                   const TemplateArgument *arguments,
                   Optional<sema::Declared> outer_declared,
                   CheckedSpan<const Optional<sema::Declared>> forwarded = {});
    struct ArgumentScopeRecord {
        /* its key: argument_scope_keys[first_word .. first_word + words) */
        uint32_t first_word = 0, words = 0, hash = 0;
        Optional<sema::Scope> scope;
    };
    OwnedArray<ArgumentScopeRecord> argument_scopes;
    OwnedArray<uint64_t> argument_scope_keys;
    /* open addressing, at most half full: a record's index plus one, 0 an
       empty slot.  It grows with the records, so that a small translation
       unit does not set up a large table */
    OwnedArray<uint32_t> argument_scope_slots;
    /* the slot of the key, or the empty one it goes to */
    size_t argument_scope_slot(uint32_t hash, uint32_t first_word,
                               uint32_t words) const;
    void grow_argument_scopes();
    bool
    explicitly_specialized_class(Optional<sema::Declared> c_declared) const;
    bool renames_parameters(const FunctionTemplate &f, uint32_t first) const;
    void bind_renamed_parameters(const FunctionTemplate &f, uint32_t first);
    AnalysisResult extraneous_template_header(SyntaxRef n);
    /* whether declaration's decl-specifier-seq has static */
    bool declared_static(SyntaxRef declaration) const;
    /* the specifiers, declarator and type of a declaration whose entity is
       found by them (declarator_apart) */
    struct DeclaratorApart {
        struct Of {
            bool placeholder = false, specialization = false, friend_ = false;
        };
        Specified specified;
        DeclaratorMeaning m;
        QualifiedType type;
        Qualifiers cv = cv_none;
        RefQualifier ref = RefQualifier::None;
        bool has_specifiers = false, defaults = false;
    };
    AnalysisResult declarator_apart(SyntaxRef declaration, uint32_t lead,
                                    DeclaratorApart::Of of,
                                    DeclaratorApart &apart);
    /* whether c is a class template's implicit instantiation (not an
       explicit specialization) */
    bool implicitly_instantiated_class(sema::Class c) const;
    /* [temp.expl.spec]/17: a member class of a specialization */
    bool member_enumeration_specialization(SyntaxRef n, SyntaxRef specifier,
                                           AnalysisResult &result);
    AnalysisResult define_member_enumeration(sema::Declared e_declared);
    void complete_static_member_array(sema::Declared e_declared);
    /* [temp.inst]/3: the implicit instantiation of a class instantiates "the
       declarations, but not ... the definitions" of its static data members:
       an inline one's initializer waits for the first use of its name */
    struct DeferredStaticInitializer {
        EntityIndex scope, defining_class;
        SyntaxRef declarator, declaration;
        SyntaxElement initializer;
        uint32_t class_instantiating = 0;
        Access access = Access::Public;
    };
    OwnedArray<DeferredStaticInitializer> deferred_static_initializers;
    bool defer_static_initializer(SyntaxRef declarator, sema::Variable e,
                                  SyntaxElement initializer,
                                  const Specified &s);
    AnalysisResult define_static_member(sema::Declared e);
    AnalysisResult define_named_static_member(sema::Declared e);
    /* a static data member the constant evaluation read before its
       initializer was instantiated: defined, then evaluated again */
    Optional<sema::Declared> static_member_read;
    /* the member enumerations of implicit specializations that an explicit
       specialization defined ([temp.expl.spec]/1.7) */
    OwnedArray<sema::Declared> explicitly_specialized_enumerations;
    /* [temp.inst]/3: "The implicit instantiation of a class template
       specialization causes ... the implicit instantiation of the
       definitions of unscoped member enumerations": a scoped one defined in
       the class has its enum-head with the class (complete: its underlying
       type is fixed) and its enumerator-list where its scope is named
       (define_member_enumeration), as the class instantiation saw it */
    struct DeferredMemberEnum {
        EntityIndex enumeration, scope, defining_class;
        SyntaxRef specifier, declaration;
        uint32_t class_instantiating = 0;
        Access access = Access::Public;
        /* analysed: its verdict, which each use takes ([temp.inst]/1: an
           instantiation ill-formed for these arguments) */
        bool done = false;
        AnalysisResult outcome = AnalysisResult::WellFormed;
    };
    OwnedArray<DeferredMemberEnum> deferred_member_enums;
    /* the enumerator-list of such a definition is analysed now */
    bool defining_deferred_enum = false;
    bool member_class_specialization(SyntaxRef n, SyntaxRef specifier,
                                     AnalysisResult &result);
    /* [temp.class.spec], [temp.expl.spec]: a class template's partial
       (parameters) or explicit specialization's definition */
    AnalysisResult
    class_specialization_definition(SyntaxRef n, SyntaxRef specifier,
                                    const OwnedArray<SyntaxRef> &parameters);
    /* [temp.class.spec.match]/3: whether the deduced arguments substituted
       into the partial specialization's give the use's */
    AnalysisResult substitute_specialization(
        uint32_t specialization, const OwnedArray<TemplateArgument> &deduced,
        const TemplateArgument *arguments, uint32_t count, bool &substituted);
    /* analysing a partial specialization's template arguments, which
       matching substitutes again (substitute_specialization) */
    uint32_t partial_arguments = 0;
    /* the partial_arguments level that a template-id's argument list has
       taken: a template-id nested in a partial specialization's arguments
       (S<int, X<T, false>>'s X<...>) is not one of the specialization's
       own arguments, which [temp.class.spec]/8 restricts */
    uint32_t partial_arguments_taken = 0;
    bool specialized_arguments = false;
    /* concept arguments met by constraint_atoms that are reference types,
       and how often one was substituted where a pointer to it is formed
       (which fails, [temp.constr.normal]/1) */
    OwnedArray<uint64_t> reference_arguments;
    uint32_t composite_concept_arguments = 0;
    /* analysing a specialization's head (with partial_arguments, or an
       explicit specialization's template-id; not in a
       nested-name-specifier, whose class is looked into): a class
       template-id there is declared, not defined ([temp.inst]/2: no completely-defined type
       is needed; instantiate_class) */
    uint32_t declaring_specializations = 0;
    /* the declarator of a function template's specialization is being
       substituted (instantiate_function_declaration): its
       noexcept-specifier is not part of the substitution ([temp.inst]/15) */
    bool substituting_function_declarator = false;
    /* the template-declaration of the member definition whose class's
       partial specialization is being matched */
    SyntaxRef declaring_member_head = 0;
    /* deducing a partial specialization's arguments from a use's
       (matching_specialization): a decltype is a non-deduced context
       whose substitution substitute_specialization checks */
    bool matching_partial = false;
    /* ... and the specialization has no template template-parameter: a
       qualified type's nested-name-specifier (typename enable_if<C>::type)
       is a non-deduced context whose substitution decides the match; with
       a template template-parameter the ordering of the matches is not
       analysed ([temp.class.order]) */
    bool matching_substituted = false;
    /* What a deduction made for partial ordering found.  While ordering is
       set deduce_type follows [temp.deduct.partial]'s rules for pack
       expansions ([temp.deduct.type]/9-10) rather than comparing two
       declarations */
    struct OrderingDeduction {
        /* a trailing pack expansion of A had nothing in P to correspond
           to it and was ignored */
        bool ignored_expansion = false;
    };
    Optional<OrderingDeduction &> ordering;
    static bool is_expansion_element(const TemplateArgument &a);
    class OrderingScope
    {
      public:
        OrderingScope(Optional<OrderingDeduction &> &at, OrderingDeduction &now)
            : slot(at), saved(at)
        {
            slot = now;
        }
        ~OrderingScope()
        {
            slot = saved;
        }
        OrderingScope(const OrderingScope &) = delete;
        OrderingScope &operator=(const OrderingScope &) = delete;

      private:
        Optional<OrderingDeduction &> &slot;
        Optional<OrderingDeduction &> saved;
    };
    /* the specialization of function_templates[class_template - 1] whose
       pattern the arguments match (0: the primary), with its parameters'
       arguments */
    AnalysisResult
    matching_specialization(SyntaxRef at, TemplateRef class_template,
                            const TemplateArgument *arguments, uint32_t count,
                            uint32_t &pattern,
                            OwnedArray<TemplateArgument> &deduced);
    AnalysisResult matching_pattern(SyntaxRef at, TemplateRef class_template,
                                    const TemplateArgument *arguments,
                                    uint32_t count, uint32_t &pattern,
                                    OwnedArray<TemplateArgument> &deduced);
    /* [temp.class]: a class template defined at namespace scope */
    AnalysisResult class_template_definition(SyntaxRef n, SyntaxRef specifier);
    /* [temp.names]/1: a simple-template-id's arguments for the class
       template function_templates[ct - 1], defaults included */
    TemplateRef bound_template_template_of(SyntaxRef id) const;
    AnalysisResult
    template_id_arguments(SyntaxRef id, TemplateRef ct,
                          OwnedArray<TemplateArgument> &arguments);
    AnalysisResult
    template_id_arguments_scoped(SyntaxRef id, TemplateRef ct,
                                 OwnedArray<TemplateArgument> &arguments);
    /* [temp.class]: a class template declared without a definition
       (template<class T> struct S;) */
    AnalysisResult class_head_abi_tag(SyntaxRef specifier, TokenIndex &tag);
    AnalysisResult class_template_declaration(SyntaxRef n,
                                              SyntaxRef elaborated);
    /* [temp.arg.template]/3: whether an argument template's parameters
       match a template template-parameter's */
    bool template_parameters_match(const FunctionTemplate &wanted,
                                   const FunctionTemplate &given);
    /* whether the template's parameters (template_parameter_entities from
       first) are another's (from other_first) of the same kinds and
       types, count of each */
    enum class DefaultsMatch { Yes, No, Unknown };
    /* [temp.arg.template]/4: class specialization c's arguments from
       position given on are its template's defaults for them */
    DefaultsMatch trailing_arguments_are_defaults(sema::Class c,
                                                  uint32_t given);
    /* inner_defaults false: [temp.over.link]/6's equivalence, which a
       default template argument is no part of */
    bool same_template_parameters(uint32_t first, uint32_t other_first,
                                  uint32_t count, bool inner_defaults = true);
    /* [temp.param]/10: a class template redeclaration's default
       template-arguments (parameters from first) merged into the record
       d's */
    AnalysisResult redeclared_template_defaults(SyntaxRef n,
                                                const FunctionTemplate &d,
                                                uint32_t first, bool defined,
                                                bool trailing = true);
    /* [temp.param]/10, /12, /14: merge default template-arguments from
       prior declaration (old_first) into redeclaration (new_first) */
    AnalysisResult merge_template_defaults(SyntaxRef n, uint32_t old_first,
                                           uint32_t new_first, uint32_t count,
                                           bool require_trailing_defaults);
    bool equivalent_template(const FunctionTemplate &f, SyntaxRef n,
                             uint32_t first, uint32_t count, QualifiedType type,
                             bool signature_only = false);
    /* [temp.mem.func]/1: a member function of a class template (or of a
       partial specialization, [temp.class.spec.mfunc]/1) defined outside
       it: the definition, analysed per specialization of the class
       (define_template_member) */
    struct TemplateMemberDefinition {
        SyntaxRef declaration = 0, definition = 0;
        /* a member template's ([temp.mem]/1) own template-declaration,
           which the definition is the declaration of */
        SyntaxRef inner = 0;
        /* the class template, and the partial specialization whose member
           it is (function_templates' index plus one; 0 the primary) */
        Optional<sema::Declared> template_entity;
        uint32_t pattern = 0;
        /* the definition's own template-parameters (template_parameter_
           entities' index) */
        uint32_t first_parameter = 0;
        /* the member's name (record_template_member) */
        TokenIndex name;
        /* [temp.mem]/1: a member of a member class template, defined
           outside both (template<class T> template<class U> R
           X<T>::Y<U>::f(P) {...}): the record of X (member_class), which
           makes the record of Y in each specialization of X, with the
           record and the specialization of X (plus one) whose parameters
           the definition's qualifier also names */
        bool member_class = false;
        uint32_t outer_record = 0, outer_instantiation = 0;
    };
    OwnedArray<TemplateMemberDefinition> template_member_definitions;
    /* record_template_member defines a member for a specialization
       complete before the member's definition (one only named, S<T> *p,
       is completed later) */
    bool defining_for_complete_specialization = false;
    /* the enum-key and enum-base of the enum-head whose name is the token
       name, as written */
    struct WrittenEnumHead {
        bool scoped = false;
        /* the enum-base's tokens as text, empty without one */
        OwnedBuffer base;
        /* ... the type they name when they are simple-type-specifier
           keywords alone ([dcl.type.simple]): int for a scoped
           enumeration without an enum-base ([dcl.enum]/5) */
        FundamentalType keyword_base = FundamentalType::None;
    };
    void written_enum_head(TokenIndex name, WrittenEnumHead &out) const;
    /* [dcl.enum]/3, [temp.mem.enum]/1: how the enum-head of the definition
       naming a member enumeration at the token name compares with the one
       class_definition declares (unknown: no declaration found, or
       enum-bases spelled differently that name a dependent type) */
    enum class EnumHeadMatch : uint8_t { Same, Different, Unknown };
    EnumHeadMatch member_enum_head_match(SyntaxRef class_definition,
                                         TokenIndex name) const;
    SyntaxRef out_of_class_member_class_function(SyntaxRef definition) const;
    TokenIndex
    dependent_name_without_typename(SyntaxElement seq,
                                    const OwnedArray<uint32_t> &names) const;
    bool
    member_class_function_unjudged(const SyntaxTail &parts,
                                   const OwnedArray<uint32_t> &names) const;
    void record_renamed_parameters(const TemplateMemberDefinition &o,
                                   const InstantiationRecord &x);
    bool parameters_renamed(uint32_t mine, uint32_t theirs,
                            uint32_t count) const;
    bool parameter_names_after_declarator(SyntaxRef definition,
                                          TokenIndex after, uint32_t mine,
                                          uint32_t theirs,
                                          uint32_t count) const;
    AnalysisResult record_template_member(const TemplateMemberDefinition &m);
    Optional<sema::Class> member_class_holder(SyntaxRef only,
                                              sema::Class specialization);
    AnalysisResult define_member_of_member_class(uint32_t member,
                                                 uint32_t index, bool recorded);
    /* the simple-template-id before the declarator-id's :: of a
       function-definition (box<T>::f), or 0; and the member's name (for an
       operator function, its operator keyword's token) */
    SyntaxRef out_of_class_member(SyntaxRef definition,
                                  Optional<TokenIndex &> name = {}) const;
    SyntaxRef out_of_class_variable_member(SyntaxRef declaration,
                                           Optional<TokenIndex &> name = {},
                                           bool class_named = false,
                                           bool partial = false) const;
    /* the member's simple-template-id of a member variable template's
       partial specialization defined outside its class (S<T>::v<U *>), or 0 */
    SyntaxRef out_of_class_partial_member(SyntaxRef declaration) const;
    SyntaxRef
    member_class_of_member_template(SyntaxRef declaration, size_t heads,
                                    Optional<TokenIndex &> name) const;
    SyntaxRef member_definition_qualifier(SyntaxRef definition,
                                          Optional<TokenIndex &> name) const;
    Optional<sema::Class>
    member_class_definition(const TemplateMemberDefinition &o,
                            sema::Class specialization, TokenIndex &name);
    bool out_of_class_constructor_template_id(SyntaxRef definition) const;
    bool out_of_class_destructor_mismatch(SyntaxRef definition);
    SyntaxRef out_of_class_nested(SyntaxRef definition,
                                  Optional<TokenIndex &> name = {}) const;
    Optional<sema::Class>
    explicit_specialization_nominated(TemplateDeclaration t, SyntaxRef nested);
    Optional<sema::Class> plain_class_nominated(SyntaxRef nested);
    AnalysisResult define_plain_member_template(SyntaxRef n,
                                                SyntaxRef definition,
                                                sema::Class c);
    AnalysisResult define_member_template_of(
        sema::Class c, SyntaxRef declaration, SyntaxRef inner,
        SyntaxRef definition, bool recorded, bool allow_redefine = false,
        uint32_t outer_member = 0, uint32_t outer_instantiation = 0);
    bool member_template_specialized(TemplateRef t) const;
    void ignore_partial_specializations(TemplateRef t);
    AnalysisResult
    define_member_class_template_of(sema::Class c, SyntaxRef declaration,
                                    SyntaxRef inner, SyntaxRef definition,
                                    bool recorded, bool specialization = false);
    AnalysisResult member_definition_of_template(SyntaxRef n,
                                                 SyntaxRef definition,
                                                 SyntaxRef inner = 0);
    /* [temp.expl.spec]/16: the implicit instantiation C<A...> whose member
       class template's member template<> template<class U> R
       C<A...>::B<U>::f() defines (member_definition_of_template's owner,
       for its next call alone) */
    Optional<sema::Class> specialized_member_owner;
    bool recorded_as(SyntaxRef node, SyntaxRef declaration) const;
    Optional<sema::Class> specialized_member_class_owner(SyntaxRef def);
    bool missing_template_headers(SyntaxElement n);
    AnalysisResult define_member_template(uint32_t member, uint32_t index,
                                          bool recorded);
    Optional<sema::Function>
    defined_special_member(sema::Class specialization,
                           const TemplateMemberDefinition &o, TokenIndex name);
    AnalysisResult member_definition_unsupported(SyntaxRef declaration,
                                                 bool recorded,
                                                 size_t refusals_before);
    /* template_member_definitions[member] for the class of
       instantiations[index]; after the template-declaration was analysed
       (declarations has it), a failure makes that unsupported */
    AnalysisResult define_template_member(uint32_t member, uint32_t index,
                                          bool recorded);
    /* instantiate_class's definition of instantiations[index]'s class */
    /* define_class_instantiation outside a substitution's immediate
       context (substituting) */
    AnalysisResult define_class_outside(SyntaxRef at, uint32_t index,
                                        Optional<sema::Declared> &c);
    AnalysisResult define_class_instantiation(SyntaxRef at, uint32_t index,
                                              Optional<sema::Declared> &c);
    /* [temp.names]/1: a simple-template-id that names a class template's
       specialization, as a type; in the scope given (0: unqualified).  An
       alias template's may be cv-qualified: its cv in *cv, refused when
       cv is null */
    AnalysisResult template_type(SyntaxRef id, sema::Scope scope,
                                 bool qualified, TypeIndex &type,
                                 Optional<Qualifiers &> cv = {});
    /* [class.dtor]/1: ~ simple-template-id names the class c */
    AnalysisResult destructor_template_id(SyntaxRef id, sema::Class c);
    AnalysisResult specialization_matching_in_progress(
        SyntaxRef at, TemplateRef class_template,
        const TemplateArgument *arguments, uint32_t count);
    /* [temp.inst]/2: the class template specialization, instantiated */
    AnalysisResult instantiate_class(SyntaxRef at, TemplateRef class_template,
                                     const TemplateArgument *arguments,
                                     uint32_t count,
                                     Optional<sema::Declared> &c,
                                     bool named_only = false);
    /* the instantiation whose class the class-specifier analysed now
       defines (its record's index plus one) */
    uint32_t class_instantiating = 0;
    /* a call whose name is a function template's (postfix-expression.cpp) */
    AnalysisResult
    template_call(SyntaxRef n, TokenIndex name, TemplateRef function_template,
                  OwnedArray<TemplateArgument> &specified, bool qualified,
                  const OwnedArray<SyntaxElement> &arguments,
                  OwnedArray<ExpressionMeaning> &early, ExpressionMeaning &f);
    /* [temp.arg.explicit]: the written template arguments of ft */
    AnalysisResult
    explicit_function_arguments(SyntaxElement id, TemplateRef ft,
                                const OwnedArray<SyntaxElement> &written,
                                const OwnedArray<bool> &expansion,
                                OwnedArray<TemplateArgument> &specified);
    /* a callee that names a function template: f, f<A...>, N::f or
       N::f<A...>; its name, the template (plus one, 0 if the callee is no
       template's name) and the template-arguments given */
    AnalysisResult template_callee(SyntaxElement callee, TokenIndex &name,
                                   TemplateRef &function_template,
                                   OwnedArray<TemplateArgument> &specified,
                                   bool &qualified);
    AnalysisResult template_callee_parts(
        SyntaxElement callee, TokenIndex &name, TemplateRef &function_template,
        OwnedArray<TemplateArgument> &specified, bool &qualified);
    /* declare()'s part for a specialization an instantiation makes */
    AnalysisResult
    declare_specialization(SyntaxRef declaration, TokenIndex id,
                           QualifiedType type, const Specified &s,
                           ExceptionSpecification exceptions,
                           Optional<sema::Declared> &declared_entity);
    /* [temp.deduct.call]: P against A, the deduced arguments by position
       (set: deduced or given) */
    /* [temp.deduct.call]/2-3: P and A of a parameter and its argument
       (of value category c) adjusted for deduce_type */
    void adjust_call_deduction(QualifiedType &p, QualifiedType &a,
                               ValueCategory c);
    /* whether a template argument of a specialization deduces any template
       parameter at position from or after */
    bool argument_deduces_parameter_from(const TemplateArgument &a,
                                         uint64_t from) const;
    bool pack_pattern_deduces(sema::Declared e_declared) const;
    /* [temp.deduct.call]/4.3: P a simple-template-id, from a base class
       of the class A; 1 deduced, 0 failed, -1 not known */
    int deduce_from_base(QualifiedType p, QualifiedType a,
                         OwnedArray<TemplateArgument> &deduced,
                         OwnedArray<bool> &set);
    bool integral_value_converts(uint64_t v, QualifiedType from,
                                 QualifiedType to, uint64_t &out) const;
    bool deduce_bound(sema::Declared parameter, uint64_t bound,
                      OwnedArray<TemplateArgument> &deduced,
                      OwnedArray<bool> &set,
                      FundamentalType source_type = FundamentalType::None);
    Optional<sema::Declared>
    pack_pattern_parameter(QualifiedType pattern) const;
    bool deduce_type(QualifiedType p, QualifiedType a,
                     OwnedArray<TemplateArgument> &deduced,
                     OwnedArray<bool> &set, bool exact = false);
    /* two decltype operands' dependent types written alike, the names bound
       to equivalent types ([temp.over.link]/5) */
    bool written_types_correspond(sema::Declared x_declared,
                                  sema::Declared y_declared,
                                  OwnedArray<TemplateArgument> &deduced,
                                  OwnedArray<bool> &set);
    /* each time deduction met a form it does not analyse (a pack not at
       the end, a template template-parameter's pack) and answered false
       without knowing: a caller that compares the count refuses */
    uint32_t deduction_unknowns = 0;
    /* implicit deduction guides that an lvalue argument made no candidate
       of ([temp.deduct.call]/3): the class template argument deduction that
       has no other candidate is ill-formed, not unknown */
    uint32_t guide_lvalue_rejections = 0;
    /* a deduction failed for the type of a non-type argument differing from
       its parameter's ([temp.deduct.type]/17): the failure is certain */
    uint32_t deduction_value_type_mismatches = 0;
    /* deductions that failed on the template's constraints (a failure the
       analysis may have wrong: fold expressions in them) */
    uint32_t deduction_constraint_failures = 0;
    /* deductions failed by an argument that does not convert to its
       non-dependent parameter (deduce_from_call, CWG1391) */
    uint32_t deduction_argument_failures = 0;
    /* ... and of those that failed by a default template argument
       ill-formed for the arguments ([temp.deduct]/5, /8) */
    uint32_t deduction_default_failures = 0;
    /* template_candidates' deductions from a call that failed */
    uint32_t deduction_call_failures = 0;
    /* whether a deduction failure of template g from the arguments may be
       one the analysis does not decide: a function argument, a _BitInt,
       a template template parameter */
    bool
    deduction_failure_undecided(TemplateRef g,
                                CheckedSpan<const ExpressionMeaning> arguments);
    /* t without the cv-qualifiers cv, an array's taken from its elements
       ([basic.type.qualifier]/3) */
    QualifiedType remove_cv(QualifiedType t, Qualifiers cv);
    /* [temp.over]/1: the usable function templates (indices plus one) of
       a held name, in declaration order */
    void function_template_overloads(Optional<sema::Declared> held_declared,
                                     OwnedArray<TemplateRef> &out);
    /* [temp.over]/1 with [namespace.def]/7: the non-template functions a
       call of a held name weighs, its own (template_name_functions) and,
       for a namespace's name, those of the name in each namespace of the
       inline namespace set around it, added to out (each once with what
       out holds) */
    void inline_set_functions(sema::Declared held_declared,
                              OwnedArray<sema::Function> &out) const;
    /* [temp.func.order] in a call of the given number of arguments
       ([temp.deduct.partial]/3.1): 1 when f is more specialized than g,
       -1 when g is more than f, 0 when neither; unknown set when analysis
       cannot tell */
    int conversion_template_order(sema::TemplateName t1, sema::TemplateName t2);
    /* [temp.deduct.partial]/3: the types that determine the ordering: a
       call's parameter types (/3.1), or the whole function type (/3.3, a
       declaration naming a specialization) */
    enum class OrderingContext : uint8_t { Call, FunctionType };
    int function_template_order(TemplateRef f, TemplateRef g, size_t arguments,
                                bool &unknown, bool f_reversed = false,
                                bool g_reversed = false,
                                OrderingContext context = OrderingContext::Call,
                                bool f_object = false, bool g_object = false);
    void with_object_parameter(TemplateRef t,
                               CheckedSpan<const QualifiedType> own,
                               CheckedSpan<const QualifiedType> other,
                               OwnedArray<QualifiedType> &out);
    bool function_type_at_least_as_specialized(TemplateRef f, TemplateRef g,
                                               OrderingDeduction &found);
    /* [temp.deduct.decl]: the one of a name's templates that a declaration
       (an explicit specialization or instantiation) of function type type
       in scope owner refers to; id the declarator-id's template-id with
       arguments written, if it is one */
    struct DeclaredTemplateId {
        SyntaxElement id;
        QualifiedType type;
        EntityIndex owner;
        Qualifiers cv;
        RefQualifier ref = RefQualifier::None;
    };
    AnalysisResult
    deduce_declared_template(SyntaxRef at, const OwnedArray<TemplateRef> &group,
                             const DeclaredTemplateId &declared,
                             TemplateRef &chosen);
    AnalysisResult deduce_declared_template_among(
        SyntaxRef at, const OwnedArray<TemplateRef> &group,
        const DeclaredTemplateId &declared, TemplateRef &chosen,
        bool check_type, bool &tied);
    AnalysisResult declared_template_matches(SyntaxRef at,
                                             TemplateRef candidate,
                                             const DeclaredTemplateId &d,
                                             bool &matches,
                                             bool check_type = false);
    /* [temp.arg]/1: the arguments from a trailing template parameter
       pack's position on, as its one pack */
    void gather_trailing_pack(TemplateRef t,
                              OwnedArray<TemplateArgument> &values);
    bool ordering_constrained(TemplateRef f);
    int constraint_subsumption_order(TemplateRef f, TemplateRef g);
    int member_constraint_order(sema::Function f, sema::Function g);
    bool declared_unknown_bound(sema::Variable v, TokenIndex name) const;
    Optional<sema::Function>
    most_constrained_of_type(Optional<sema::Declared> first_declared,
                             Optional<sema::Function> match, QualifiedType type,
                             Qualifiers cv, RefQualifier ref);
    /* a constraint's atoms in disjunctive normal form: the clauses of
       conjoined atoms, clause_end between them; none is one empty clause */
    struct ConstraintBinding {
        uint32_t name = 0;
        uint64_t value = 0;
    };
    static constexpr uint64_t clause_end = ~uint64_t{0};
    static void conjoin_atom(OwnedArray<uint64_t> &atoms, uint64_t atom);
    bool atoms_subsume(const OwnedArray<uint64_t> &p,
                       const OwnedArray<uint64_t> &q) const;
    /* [temp.constr.fold] (C++26): each fold expanded constraint met, its
       atom and its pattern's, fold_patterns[first, first + count) */
    struct FoldAtom {
        uint64_t atom = 0;
        bool conjunction = false;
        uint32_t first = 0, count = 0;
    };
    OwnedArray<FoldAtom> fold_atoms;
    OwnedArray<uint64_t> fold_patterns;
    bool fold_subsumes(uint64_t p, uint64_t q) const;
    bool fold_atom(SyntaxElement e, sema::Scope scope,
                   const OwnedArray<ConstraintBinding> &env,
                   OwnedArray<uint64_t> &atoms, unsigned depth);
    void function_template_atoms(TemplateRef f, OwnedArray<uint64_t> &atoms);
    /* the disjunctions constraint_atoms has split into clauses, bounded
       because each doubles them */
    uint32_t disjunctions_expanded = 0;
    /* constraint_atoms kept a large disjunction as one atom */
    bool constraint_atoms_truncated = false;
    void constraint_atoms(SyntaxElement e, sema::Scope scope,
                          const OwnedArray<ConstraintBinding> &env,
                          OwnedArray<uint64_t> &atoms, unsigned depth);
    void concept_atoms(TemplateRef ct, const OwnedArray<uint64_t> &arguments,
                       OwnedArray<uint64_t> &atoms, unsigned depth);
    /* a template argument of literals alone, tokens [first, end) */
    struct LiteralArgument {
        TokenIndex first = 0, end = 0;
        uint64_t hash = 0;
    };
    /* each one analysed once */
    OwnedArray<LiteralArgument> known_literal_arguments;
    void literal_arguments(SyntaxElement e, OwnedArray<LiteralArgument> &out);
    bool only_literals(SyntaxElement e) const;
    uint64_t constraint_mapping(SyntaxElement a,
                                const OwnedArray<ConstraintBinding> &env);
    uint64_t concept_argument_mapping(SyntaxElement a,
                                      const OwnedArray<ConstraintBinding> &env);
    sema::Scope constraint_qualifier(sema::Scope scope, SyntaxElement q);
    Optional<sema::Declared> constraint_member_concept(sema::Scope scope,
                                                       TokenIndex i);
    void specialization_atoms(uint32_t s, OwnedArray<uint64_t> &atoms);
    bool more_constrained_specialization(uint32_t s, uint32_t t);
    bool template_parameter_alone(TemplateRef t, uint32_t i) const;
    bool template_specialization_parameter(TemplateRef t, uint32_t i) const;
    bool non_deduced(QualifiedType t) const;
    bool pointer_to_non_deduced(QualifiedType t) const;
    bool member_of_unknown_specialization(QualifiedType t) const;
    bool names_unknown_specialization(QualifiedType t) const;
    /* a type partial ordering compares with deduce_type's rules alone;
       pack_argument set when a specialization in it has a pack of
       arguments */
    bool may_name_template(QualifiedType t, sema::TemplateName tt) const;
    bool orderable(QualifiedType t, bool packs,
                   Optional<bool &> pack_argument = {},
                   Optional<unsigned &> value_kinds = {}) const;
    bool at_least_as_specialized(TemplateRef f, TemplateRef g, size_t arguments,
                                 bool &unknown, OrderingDeduction &found,
                                 bool f_reversed = false,
                                 bool g_reversed = false, bool f_object = false,
                                 bool g_object = false);
    /* [temp.class.order]: whether partial specialization s (index plus
       one) is at least as specialized as t */
    bool deduced_to_same_position(const TemplateArgument &a, uint32_t k) const;
    bool structure_parameter_positions(uint32_t s,
                                       OwnedArray<uint32_t> &positions) const;
    bool dependent_member_type(QualifiedType t) const;
    bool class_at_least_as_specialized(uint32_t s, uint32_t t, bool &unknown,
                                       OrderingDeduction &found);
    OwnedArray<TemplateArgument> template_arguments;
    /* [temp.variadic]: the elements of the packs among template arguments
       (template_argument::kind_t::pack) */
    OwnedArray<TemplateArgument> pack_arguments;
    /* Packs returned by make_pack, indexed separately from their elements:
       an overlapping element sequence may appear only after a pack exists. */
    OwnedArray<TemplateArgument> canonical_packs;
    RecordChains canonical_packs_by_key;
    TemplateArgument make_pack(CheckedSpan<const TemplateArgument> elements);
    uint32_t pattern_pack(const FunctionTemplate &ft, QualifiedType p,
                          QualifiedType a, size_t count, uint32_t wanted);
    bool pack_base_aggregate(const FunctionTemplate &record,
                             ClassSpecifier specifier) const;
    bool placeholder_type_deduces(QualifiedType x, QualifiedType y) const;
    bool deduces_placeholder_pointer(QualifiedType x, QualifiedType y) const;
    bool deduce_argument(const TemplateArgument &x, const TemplateArgument &y,
                         OwnedArray<TemplateArgument> &d,
                         OwnedArray<bool> &set);
    bool deduce_pack_argument(const TemplateArgument &x,
                              const TemplateArgument &y,
                              OwnedArray<TemplateArgument> &d,
                              OwnedArray<bool> &set);
    /* a template parameter pack: template_parameter_entities[i]'s */
    bool template_parameter_is_pack(uint32_t i) const;
    bool template_parameter_entity_is_pack(sema::Declared p_declared) const;
    bool names_template_parameter_pack(QualifiedType t) const;
    /* [temp.variadic]/1: an instantiation's packs (entity::Kind::pack, the
       elements pack_elements[value .. + member_count)), and the element
       their names denote while a pack expansion's pattern is analysed
       for it (expanding) */
    OwnedArray<sema::Declared> pack_elements;
    bool expanding = false;
    uint32_t expansion_element = 0;
    struct ExpansionScope {
        SemanticAnalysis &self;
        bool saved_expanding;
        uint32_t saved_element;
        bool saved_type_id;
        ExpansionScope(SemanticAnalysis &s, bool active, uint32_t element,
                       bool in_type_id = false)
            : self(s), saved_expanding(s.expanding),
              saved_element(s.expansion_element),
              saved_type_id(s.type_id_expansion)
        {
            if (active) {
                s.expanding = true;
                s.expansion_element = element;
                if (in_type_id)
                    s.type_id_expansion = true;
            }
        }
        ~ExpansionScope()
        {
            self.expanding = saved_expanding;
            self.expansion_element = saved_element;
            self.type_id_expansion = saved_type_id;
        }
    };
    /* [dcl.init.aggr]/4.2: for the clauses of the list being aggregate
       initialized, the element of the pack each one expands (a clause that
       is no pack expansion's pattern: no_expansion), or null */
    static constexpr uint32_t no_expansion = 0xffffffffu;
    Optional<const OwnedArray<uint32_t> &> clause_packs;
    AnalysisResult clause_expression(const OwnedArray<SyntaxElement> &clauses,
                                     size_t i, ExpressionMeaning &e);
    bool bound_pack_is_dependent(sema::Declared e) const;
    Optional<sema::Pack>
    make_bound_pack(sema::Scope scope, uint32_t name,
                    CheckedSpan<const sema::Declared> elements);
    /* the pack an identifier names from the current scope, or 0 */
    Optional<sema::Pack> find_pack(uint32_t name) const;

  public:
    /* the type that stands for an enclosing instantiation's pack in a
       written pattern (collect_written_bindings); 0 until one is made */
    TypeIndex substituted_pack_type = 0;

  private:
    /* [temp.variadic]/5: the number of elements of the packs the pattern
       [first, end) names (false: none, packs of different lengths, or a
       pack expansion within it); own set when it names none but a pack of
       the template's own declaration (own_pack_parameter) */
    bool expansion_count(TokenIndex first, TokenIndex end, uint32_t &count,
                         Optional<bool &> own = {}) const;
    /* expression(pattern) for the element i of the packs it names */
    AnalysisResult expansion_element_expression(SyntaxElement pattern,
                                                uint32_t i,
                                                ExpressionMeaning &m);
    /* [expr.prim.fold] */
    AnalysisResult fold(SyntaxRef n, ExpressionMeaning &m);
    /* an initializer-list with a pack expansion (an ellipsis child) */
    bool has_pack_expansion(SyntaxElement list) const;
    RecordTable<InstantiationRecord, InstantiationRef> instantiations;
    /* the explicit specializations (function_templates indexes, one-based)
       that an explicit instantiation named: a second is not judged */
    OwnedArray<uint32_t> specializations_instantiated;
    void want_definition(InstantiationRecord &x, uint32_t index);
    AnalysisResult
    quiet_definition_failed(SyntaxRef at, uint32_t index, AnalysisResult r,
                            Optional<const UnsupportedConstruct &> cause);
    /* the instantiation record of the template's specialization for the
       arguments, plus one; 0 if there is none yet */
    uint32_t find_instantiation(Optional<sema::TemplateName> t_template_name,
                                const TemplateArgument *a,
                                uint32_t count) const;
    /* instantiations in 64K buckets by a hash of template and arguments,
       none of which changes once recorded */
    mutable RecordChains instantiations_by_key;
    static size_t instantiation_bucket(Optional<sema::Declared> t_declared,
                                       const TemplateArgument *a,
                                       uint32_t count);
    /* a new instantiation record of function template ft (its entity the
       template's) for the arguments, with a block scope in the template's
       enclosing scope binding the template-parameters' names to them
       (bind_template_argument); its index */
    uint32_t record_instantiation(const FunctionTemplate &ft,
                                  const TemplateArgument *arguments,
                                  uint32_t count);
    /* [temp.inst]/1: the specialization of the template for the
       arguments, instantiated (or found, if it already was) */
    AnalysisResult instantiate(SyntaxRef at, sema::TemplateName template_entity,
                               const TemplateArgument *arguments,
                               uint32_t count,
                               Optional<sema::Declared> &specialization);
    /* [temp.deduct]/1: "When a function template specialization is
       referenced, all of the template arguments shall have values"; the
       arguments deduced from a call's ([temp.deduct.call]); on entry
       those the call specifies ([temp.arg.explicit]) */
    /* [temp.deduct.call]/1: the elements of a braced-init-list argument,
       analysed for the deduction of std::initializer_list<P'> and P'[N]
       (not known when they are not plain expressions) */
    AnalysisResult braced_deduction_elements(SyntaxElement list,
                                             ExpressionMeaning &m);
    AnalysisResult deduce_initializer_list(SyntaxElement braced,
                                           sema::Variable e,
                                           QualifiedType &type,
                                           InitializedValue &value, bool &done);
    OwnedArray<ExpressionMeaning> braced_elements;
    /* ... deduced from the argument m of parameter type p: 1 deduced, 0
       a non-deduced context, -1 deduction failed */
    int deduce_from_braced_list(QualifiedType p, const ExpressionMeaning &m,
                                OwnedArray<TemplateArgument> &deduced,
                                OwnedArray<bool> &set, uint32_t first_deducible,
                                bool &unknown);
    bool explicit_pack_parameters(
        const FunctionTemplate &ft, QualifiedType expansion,
        const OwnedArray<TemplateArgument> &explicit_arguments,
        OwnedArray<QualifiedType> &parameters);
    AnalysisResult
    deduce_from_call(SyntaxRef at, TemplateRef function_template,
                     CheckedSpan<const ExpressionMeaning> arguments,
                     OwnedArray<TemplateArgument> &deduced,
                     Optional<bool &> failed = {});
    /* [class.mem]/6: member function bodies of nested classes, analysed
       at the closing } of the outermost class being defined */
    struct DeferredBody {
        sema::Class c;
        SyntaxRef body;
        /* the class's implicit definitions (body: its class-specifier),
           whose default member initializers are a complete-class context
           of the enclosing class too ([class.mem]/6) */
        bool implicit = false;
    };
    OwnedArray<DeferredBody> nested_bodies;
    /* [temp.inst]/4: class template member bodies that wait until another
       class is complete or until the member is needed. A nonzero function
       identifies the member whose use triggers instantiation. */
    struct PostponedBody {
        Optional<sema::Declared> c;
        SyntaxRef body;
        Optional<sema::Scope> scope;
        SyntaxRef declaration;
        Optional<sema::Declared> function;
        /* a member definition outside the class (template_member_definitions
           index + 1) of the specialization instantiations[instantiation]:
           defined when a member it may define is needed ([temp.inst]/2-4) */
        uint32_t member_definition = 0;
        uint32_t instantiation = 0;
        /* the member definition follows the class's explicit instantiation
           definition, which did not instantiate it ([temp.explicit]/12):
           it waits for use */
        bool after_explicit_instantiation = false;
        bool implicit = false;
        /* an inline function of namespace scope, defined (its whole
           function-definition analysed again) once used */
        bool free_function = false;
        /* its parameters (postponed_parameters), from its declarator */
        uint32_t first_parameter = 0, parameter_count = 0;
    };
    OwnedArray<ParameterMeaning> postponed_parameters;
    /* emitted_functions_needed's functions and variables not yet needed,
       and the entities it has looked at */
    OwnedArray<sema::Declared> emitted_candidates;
    OwnedArray<Inert, EntityIndex> emitted_inert;
    uint32_t emitted_scanned = 1;
    OwnedArray<PostponedBody> postponed_bodies;
    /* postponed_bodies by the entity a use finds them by
       (postponed_body_key): analyse_postponed_body's candidates for a
       function, in order, without a scan of them all (72 million entries
       visited in a V8 TU's 1470 calls) */
    RecordChains postponed_bodies_by_key;
    static uint32_t postponed_body_key(const PostponedBody &b);
    void postponed_body_candidates(sema::Function f, size_t from,
                                   OwnedArray<uint32_t> &out);
    /* [temp.explicit]/10, /12: an explicit instantiation definition of a
       class or function: the entity it instantiates, its declaration, and
       the verdict of the definitions it instantiates (the worst: a body
       ill-formed for these arguments, or one the analysis does not follow,
       body_failures[failure - 1]), which the declaration takes at the end
       of the unit (instantiate_pending) */
    struct ExplicitInstantiationUnit {
        Optional<sema::Declared> entity;
        SyntaxRef declaration = 0;
        AnalysisResult verdict = AnalysisResult::WellFormed;
        uint32_t failure = 0;
        /* verdict ill-formed: an error of a construct that named a
           template argument ([temp.res]/6, /8: one that names none is the
           template's, reported at its definition) */
        bool argument_dependent = false;
    };
    OwnedArray<ExplicitInstantiationUnit> explicit_instantiations;
    void explicit_instantiation_record(sema::Declared e, SyntaxRef declaration);
    bool explicit_instantiation_takes_verdict(
        const ExplicitInstantiationUnit &x) const;
    /* a definition the explicit instantiation of e instantiated was
       analysed: its result r, its first refusal body_failures[failure - 1] */
    void explicit_instantiation_verdict(sema::Declared e_declared,
                                        AnalysisResult r, uint32_t failure,
                                        bool argument_dependent);
    bool member_definition_wanted(const PostponedBody &b);
    int definition_parameter_count(SyntaxRef definition) const;
    TokenIndex member_definition_name(const TemplateMemberDefinition &o);
    /* the member class X<T>::Y::Z names in specialization (X<T>'s):
       the defined class of the identifiers after the first name, 0 when
       one is missing or undefined */
    Optional<sema::Class> nested_member_class(SyntaxRef qualifier,
                                              sema::Class specialization);
    Optional<sema::Class>
    member_definition_owner(const TemplateMemberDefinition &o,
                            sema::Class specialization);
    bool member_definition_written(TokenIndex name, sema::TemplateName pattern);
    Optional<sema::Declared> sole_member_pattern(sema::Declared f_declared,
                                                 sema::Class c,
                                                 TokenIndex name);
    uint32_t member_definition_lookup_id(const TemplateMemberDefinition &o,
                                         TokenIndex name);
    void define_waiting_members(sema::Class scope, TokenIndex name,
                                bool define = true, uint32_t operator_id = 0);
    AnalysisResult defer_or_define_member(uint32_t m, uint32_t index,
                                          bool recorded = true);
    bool postpone_member_bodies = false;
    AnalysisResult analyse_function_body(SyntaxRef definition,
                                         SyntaxElement compound,
                                         SyntaxElement ctor_initializer = {},
                                         SyntaxElement handlers = {});
    /* the function-body of either form: ctor-initializer_opt compound-statement or a
       function-try-block ([except.pre]/1) */
    AnalysisResult analyse_any_function_body(SyntaxRef definition,
                                             FunctionBody body);
    AnalysisResult analyse_function_body_of(SyntaxRef definition,
                                            SyntaxElement compound,
                                            SyntaxElement ctor_initializer,
                                            SyntaxElement handlers);
    /* [except.pre]/1, [except.handle]: a function-try-block's handlers, a try_statement whose a is 0 */
    AnalysisResult function_handlers(SyntaxElement handler_seq,
                                     SemanticIndex &built);
    AnalysisResult handlers(SyntaxElement n,
                            CheckedSpan<const SyntaxElement> parts,
                            SemanticIndex &built,
                            Optional<sema::Declared> conflicts_declared = {});
    /* [class.base.init]: a constructor's member initializations, the
       statements of a block (function_body's b) */
    /* [class.union.anon]: whether e and p, initialized members of one
       class, are one member or members of different alternatives of a
       union */
    bool exclusive_initializers(sema::Field e,
                                Optional<sema::Field> p_field) const;
    AnalysisResult
    ctor_initializer(SyntaxElement list, SemanticIndex &built,
                     Optional<const struct InheritedCall &> inherited = {});
    void collect_labels(SyntaxElement s);
    /* collect_labels: the block whose declarations are being read */
    TokenIndex block_begin, block_end;
    uint32_t label_name(TokenIndex at);
    AnalysisResult gnu_local_label_declaration(GnuLocalLabelDeclaration n,
                                               SemanticIndex &built);
    /* the statement functions give the statement's node in built (when
       well-formed) */
    AnalysisResult statement(SyntaxElement s, SemanticIndex &built);
    AnalysisResult attributed_statement(Statement n, SemanticIndex &built);
    /* [ext:clang_musttail] musttail on the return statement built: clang's
       rules (built's op is then 1: a tail call or an error in lowering) */
    AnalysisResult musttail_return(Statement n, SemanticIndex &built);
    bool musttail_similar(QualifiedType a, QualifiedType b) const;
    /* a substatement ([stmt.pre]/2): a block scope of its own whose
       outermost names shall not redeclare conflicts' */
    AnalysisResult substatement(SyntaxElement s,
                                Optional<sema::Declared> conflicts_declared,
                                SemanticIndex &built);
    AnalysisResult
    compound_statement(CompoundStatement n,
                       Optional<sema::Declared> conflicts_declared,
                       SemanticIndex &built);
    AnalysisResult block_items(SyntaxRef n, SemanticIndex &built);
    AnalysisResult expression_statement(ExpressionStatement n,
                                        SemanticIndex &built);
    AnalysisResult consteval_if_statement(SelectionStatement n,
                                          SemanticIndex &built);
    AnalysisResult selection_statement(SelectionStatement n,
                                       SemanticIndex &built);
    AnalysisResult iteration_statement(IterationStatement n,
                                       SemanticIndex &built);
    /* [except.pre]: a try-block, and one of its handlers */
    bool entry_label(SyntaxElement n, bool switched) const;
    AnalysisResult try_block(TryBlock n, SemanticIndex &built);
    /* conflicts: a function-try-block's parameter scope, whose names the handler shall not
       redeclare ([basic.scope.block]/2) */
    AnalysisResult handler(Handler n, SemanticIndex &built,
                           Optional<sema::Declared> conflicts_declared = {});
    /* [stmt.ranged]: the range-based for statement n, whose
       for-range-declaration is its child declaration */
    AnalysisResult range_based_for(SyntaxRef n, uint32_t declaration,
                                   SemanticIndex &built);
    AnalysisResult exposition_variable(SyntaxRef n, TokenIndex at,
                                       ExpressionMeaning &m, QualifiedType type,
                                       bool named, SemanticIndex &declaration,
                                       ExpressionMeaning &variable);
    AnalysisResult range_call(SyntaxRef n, TokenIndex at,
                              const ExpressionMeaning &range, uint32_t name,
                              bool member, ExpressionMeaning &m);
    AnalysisResult for_range_declaration(SyntaxElement d,
                                         const ExpressionMeaning &element,
                                         SemanticIndex &built);
    /* ---- [dcl.struct.bind] structured bindings (structured-binding.cpp) */
    /* the structured binding declaration whose ref-qualifier_opt [
       identifier-list ] starts at child first of declaration, its
       decl-specifier-seq's meaning s; supplied: its initializer, analysed
       ("= E", [stmt.ranged]/1), else its last children's.  Its variables
       go to block_variables */
    AnalysisResult structured_binding_declaration(
        SyntaxRef declaration, uint32_t first, const Specified &s,
        Optional<const ExpressionMeaning &> supplied);
    /* the expression the structured binding b names, at t */
    AnalysisResult structured_binding_use(TokenIndex t,
                                          sema::Declared b_declared,
                                          ExpressionMeaning &m);
    /* an unnamed variable of the declaration (e, r_i, the array e's
       elements are copied from) of type type, initialized by m */
    AnalysisResult binding_variable(SyntaxRef n, ExpressionMeaning &m,
                                    QualifiedType type, bool named,
                                    InitForm form, Optional<sema::Declared> &v);
    AnalysisResult array_binding_object(SyntaxRef n, TokenIndex at,
                                        ExpressionMeaning &m,
                                        const Specified &s, bool direct,
                                        Optional<sema::Declared> &e);
    AnalysisResult tuple_trait_member(SyntaxRef n, const char *trait,
                                      bool indexed, uint32_t i,
                                      QualifiedType type, const char *member,
                                      Optional<sema::Declared> &found);
    AnalysisResult array_element(SyntaxRef n, TokenIndex at,
                                 ExpressionMeaning &object, uint64_t i);
    AnalysisResult tuple_size_of(SyntaxRef n, QualifiedType type, bool &found,
                                 uint64_t &value);
    AnalysisResult tuple_element_of(SyntaxRef n, uint32_t i, QualifiedType type,
                                    QualifiedType &element);
    AnalysisResult binding_get_call(SyntaxRef n, TokenIndex at, uint32_t i,
                                    sema::Variable e, QualifiedType type,
                                    ExpressionMeaning &m);
    AnalysisResult index_argument(SyntaxRef n, TemplateRef template_index,
                                  uint32_t i, TemplateArgument &out);
    AnalysisResult binding_members_class(SyntaxRef n, sema::Class c,
                                         Optional<sema::Declared> &holder);
    uint32_t binding_member_count(sema::Class c) const;
    /* the class template std::NAME, plus one (0: none declared) */
    AnalysisResult std_class_template(SyntaxRef n, const char *name,
                                      TemplateRef &template_index);
    /* the variables binding_variable makes: entity::Linkage::None automatic,
       else of static storage duration with this linkage (at namespace
       scope) */
    Entity::Linkage binding_storage = Entity::Linkage::None;
    AnalysisResult jump_statement(JumpStatement n, SemanticIndex &built);
    AnalysisResult labeled_statement(LabeledStatement n, SemanticIndex &built);
    AnalysisResult case_value(SyntaxRef n, SyntaxElement value,
                              size_t innermost, uint64_t &out);
    AnalysisResult case_label(SyntaxRef n, SyntaxElement low,
                              SyntaxElement high, size_t innermost,
                              uint64_t &lo, uint64_t &hi);
    /* RAII guard for nested function analysis (saves/restores function_state,
       block_variables, current_scope, and current_declaration) */
    struct FunctionScope {
        SemanticAnalysis &self;
        FunctionContext enclosing_function;
        OwnedArray<sema::Declared> enclosing_block_variables;
        Optional<sema::Scope> enclosing_scope;
        SyntaxRef enclosing_declaration;
        explicit FunctionScope(SemanticAnalysis &s)
            : self(s), enclosing_function(std::move(s.function_state)),
              enclosing_block_variables(
                  static_cast<OwnedArray<sema::Declared> &&>(
                      s.block_variables)),
              enclosing_scope(s.current_scope),
              enclosing_declaration(s.current_declaration)
        {
            s.function_state = FunctionContext();
            s.block_variables = OwnedArray<sema::Declared>();
        }
        FunctionScope(const FunctionScope &) = delete;
        FunctionScope &operator=(const FunctionScope &) = delete;
        ~FunctionScope()
        {
            self.function_state = std::move(enclosing_function);
            self.block_variables = static_cast<OwnedArray<sema::Declared> &&>(
                enclosing_block_variables);
            self.current_scope = enclosing_scope.value();
            self.current_declaration = enclosing_declaration;
        }
    };
    /* RAII guard for temporary function-parameter list parsing (e.g.
       requires-expressions and trailing requires-clauses) */
    struct FunctionParameterGuard {
        SemanticAnalysis &self;
        FunctionDeclarator saved;
        explicit FunctionParameterGuard(SemanticAnalysis &s, bool clear = true)
            : self(s), saved(s.save_function_declarator(clear))
        {
        }
        FunctionParameterGuard(const FunctionParameterGuard &) = delete;
        FunctionParameterGuard &
        operator=(const FunctionParameterGuard &) = delete;
        ~FunctionParameterGuard()
        {
            self.restore_function_declarator(std::move(saved));
        }
    };
    /* operand: the operand's node, initialized as the result (0: none) */
    AnalysisResult return_statement(SyntaxRef n, SemanticIndex &operand);
    /* the variables declared at block scope, in order, until the
       declaration statement that declares them takes them */
    OwnedArray<sema::Declared> block_variables;
    /* the declaration statement of block_variables[first ..] */
    SemanticIndex declaration_statements(size_t first, TokenIndex at);
    SyntaxRef node_of(SyntaxElement c) const;
    /* a condition's declarator is analysed ([stmt.pre]/4) */
    bool in_condition = false;
    /* [stmt.pre]: a condition, its value converted to bool (or, for a
       switch, the condition's value promoted: m) */
    AnalysisResult condition(SyntaxElement c, bool for_switch,
                             ExpressionMeaning &m);
    AnalysisResult switch_class_condition(SyntaxRef at, ExpressionMeaning &m,
                                          bool ambiguity_is_error = true);
    AnalysisResult switch_condition(SyntaxRef at, ExpressionMeaning &m);
    /* [stmt.dcl]/3: a jump from from to to bypasses no initialization */
    bool jump_bypasses(JumpPoint from, JumpPoint to) const;
    bool in_scope(JumpPoint variable, JumpPoint at) const;
    /* [expr.call] */
    AnalysisResult call(SyntaxRef n, ExpressionMeaning &m);

    /* ---- overloading ([over]) ---- */
  public:
    /* the template a placeholder for a deduced class type names: a class
       template's own entity; another name (an alias template's) as it is */
    EntityIndex deduced_template_name(EntityIndex named_template) const
    {
        TemplateRef ct = class_template_of(declared_or_none(named_template));
        if (!ct)
            return named_template;
        return function_templates[ct].entity;
    }
    /* [ext:gnu_pragmas] #pragma GCC visibility at token i, as the
       attribute's flag */
    GnuFlags pragma_visibility(TokenIndex i) const;
    /* ... any is written in the translation unit */
    bool visibility_pragmas() const
    {
        return tokens.files.visibility_pushes != 0;
    }
    /* a function template's specialization (entity::instantiation): its
       template and its arguments, for its name ([abi:mangle.name]) */
    Optional<sema::Declared> specialized_template(EntityIndex e) const
    {
        if (!e || !entity_table[e].instantiation)
            return {};
        return instantiations[entity_table[e].instantiation].template_entity;
    }
    /* the function-definition of function template t (0: not defined) */
    SyntaxRef template_definition(sema::Declared t) const
    {
        return function_templates[entity_table[t].template_record].definition;
    }
    /* [abi:mangle.requires-clause]: the requires-clause of the function
       template t's template-head (none: no bits), its template parameter
       and the concept a token of it names (0: neither) */
    SyntaxElement template_trailing_constraint(sema::TemplateName t) const;
    SyntaxElement template_constraint(sema::TemplateName t) const;
    /* [expr.prim.lambda]/1: a generic lambda's requires-clause's
       constraint-expression (none: no bits); trailing: whether it follows
       the lambda-declarator's parameters */
    SyntaxElement lambda_constraint(SyntaxRef n,
                                    Optional<bool &> trailing = {}) const;
    /* the invented template-parameters of lambda-expression n
       ([expr.prim.lambda.closure]/3) */
    uint32_t invented_parameter_count(SyntaxRef n) const;
    /* [dcl.fct.def.general]/8, [ext:clang_predefined_names]: the characters
       (no NUL) of the name `form` of function f, as clang spells it; false
       when it cannot be (a typedef-name clang prints is lost); a raw
       literal's (PredefinedNameForm::raw_literal) from token at */
    /* [ext.clang] blocks: a block literal's call operator and the function around
       the block, whose name __func__ in the block is built from */
    struct BlockFunction {
        sema::Function call;
        sema::Function outer;
    };
    OwnedArray<BlockFunction> block_functions;
    /* the function around the blocks f is in; no entity when f is none */
    Optional<sema::Declared>
    function_around_block(Optional<sema::Function> f) const;
    bool predefined_name_text(Optional<sema::Function> f,
                              PredefinedNameForm form, OwnedBuffer &out,
                              TokenIndex at) const;
    /* set when a type's class template specialization was spelled in a
       parameter or return type: clang prints the typedef-name or alias the
       source used there (std::string), which a canonical type does not keep */
    bool pretty_sugar_lost = false;
    /* the specialization whose template parameters' names are spelled as their
       arguments: a function around the one __PRETTY_FUNCTION__ names */
    Optional<sema::Function> pretty_substituted;
    /* no template arguments in parameter lists: keep_pretty_function's second
       attempt */
    bool pretty_as_written = false;
    /* __PRETTY_FUNCTION__'s characters per function, made where the
       analysis meets it (keep_pretty_function) */
    struct PrettyText {
        sema::Function function;
        uint32_t first = 0, length = 0;
    };
    OwnedArray<PrettyText> pretty_texts;
    OwnedBuffer pretty_characters;
    bool keep_pretty_function(sema::Function f);
    /* [impl.clang] preferred_name(N) on a class template's
       declaration: the typedef-name N clang prints for the specialization
       N denotes (libc++'s std::string for basic_string<char>) */
    struct PreferredName {
        EntityIndex template_entity = 0, name = 0;
    };
    OwnedArray<PreferredName> preferred_names;
    /* (true when there is one and each names a typedef of a specialization
       of t; none is kept otherwise) */
    bool note_preferred_names(sema::TemplateName t, TokenIndex first,
                              TokenIndex end);
    /* the number of class specialization c's template arguments clang
       prints: the trailing ones equal to their defaults left out */
    uint32_t shown_template_arguments(sema::Class c);
    /* the name of template-parameter i of template entity t (0: none) */
    uint32_t template_parameter_name(sema::Declared t, uint32_t i) const
    {
        const FunctionTemplate &f =
            function_templates[entity_table[t].template_record];
        return entity_table[template_parameter_entities[f.first_parameter + i]]
            .name;
    }
    /* [namespace.qual]/2: what name names in namespace ns, a member of ns
       or of an unnamed or inline namespace of it (their using-directives,
       [namespace.unnamed]/1, [namespace.def]/5), the first found; 0 none */
    EntityIndex namespace_member(EntityIndex ns, uint32_t name) const
    {
        if (EntityIndex e = entity_table.find(ns, name))
            return e;
        for (const UsingDirectiveRecord &u : using_directives)
            if (u.scope == ns && u.nominated != ns &&
                entity_table[u.nominated].kind ==
                    Entity::Kind::NamespaceEntity &&
                (!entity_table[u.nominated].name ||
                 entity_table[u.nominated].inline_))
                if (EntityIndex e = namespace_member(u.nominated, name))
                    return e;
        return {};
    }
    bool type_argument_expected(TokenIndex t) const;
    /* whether the name held by entity held denotes a variable template */
    bool names_variable_template(Optional<sema::Declared> held) const
    {
        return variable_template_of(held) != 0;
    }
    /* whether type t names a template parameter (is dependent) */
    bool type_depends_on_template_parameter(QualifiedType t) const
    {
        return depends_on_template_parameter(t);
    }
    /* whether the name held by entity held denotes a function template
       (a non-member's, as a callee's unresolved name is mangled) */
    bool names_function_template(Optional<sema::Declared> held) const
    {
        return static_cast<bool>(function_template_of(held));
    }
    /* ... or a class's member template (Is<E>() written in the class) */
    bool names_member_template(Optional<sema::Declared> held) const
    {
        return static_cast<bool>(member_templates_of(held));
    }
    /* the number of template-parameters of template entity t */
    uint32_t template_parameter_count(sema::Declared t) const
    {
        return function_templates[entity_table[t].template_record]
            .parameter_count;
    }
    /* the form of template-parameter i of template entity t: a type
       parameter, a non-type one (of type value_type) or a template
       template one, and whether it is a pack */
    enum class TemplateParameterFormKind { Type, Value, Template };
    TemplateParameterFormKind
    template_parameter_kind(sema::TemplateName t, uint32_t i, bool &pack,
                            QualifiedType &value_type) const;
    /* template t's own parameter token i names, or that of a class
       template t is a member of (from the innermost out) */
    Optional<sema::Declared> constraint_parameter(sema::TemplateName t,
                                                  TokenIndex i) const;
    /* whether parameter p is one of t's own (not of an enclosing class
       template's) */
    Optional<sema::Declared>
    constraint_alias_parameter(sema::TemplateName t, TokenIndex i,
                               Optional<sema::Class> members = {}) const;
    Optional<sema::Declared>
    constraint_own_type_parameter(sema::TemplateName t,
                                  uint64_t position) const;
    Optional<sema::Declared>
    constraint_own_value_parameter(sema::TemplateName t,
                                   uint64_t position) const;
    /* the type-id of a member alias-declaration of class members named by
       token i (using B = maybe_const<C, V>;), none for another name */
    SyntaxElement aliased_type(SyntaxRef declaration) const;
    SyntaxElement constraint_member_alias_type_id(Optional<sema::Class> members,
                                                  TokenIndex i) const;
    bool constraint_parameter_is_own(sema::TemplateName t,
                                     sema::Declared p) const;
    /* the template whose specialization class s is, a partial
       specialization as it is */
    TemplateRef pattern_of_specialization(sema::Scope s) const;
    /* of parameter p of a class template function template t is a member
       of: the number of class templates that one is itself a member of */
    uint64_t enclosing_parameter_level(sema::TemplateName t,
                                       sema::Declared p) const;
    /* whether template parameter entity p is a pack (the mangler's
       candidates of one position: a pack and a non-pack differ) */
    bool template_parameter_pack(sema::Declared p) const
    {
        return template_parameter_entity_is_pack(p);
    }
    /* [abi:mangle.template-arg] whether clang writes a template-param-decl
       before a template argument (named) whose template-parameter-list is
       not its template template-parameter's (parameter i of function
       template t): declared that parameter, whose parameters (types only)
       the decl lists, or 0 when they agree.  False when it has no rule for
       it */
    bool
    template_argument_declaration(sema::TemplateName t, uint32_t i,
                                  sema::TemplateName named,
                                  Optional<sema::Declared> &declared) const;
    /* a local parameter of a requires-expression, as the mangler names it:
       its name and declared cv-qualifiers */
    struct RequirementParameter {
        uint32_t name = 0;
        Qualifiers cv;
    };
    /* the type a type-id written in t's requires-clause names, analysed in
       t's template-parameter scope (what [abi:mangle.template-args] spells) */
    bool constraint_type(sema::TemplateName t, SyntaxElement written,
                         QualifiedType &type,
                         Optional<sema::Class> members) const;
    /* the type of member_class's member alias that token i names, in the
       terms of the parameters of the partial specialization member_class
       is of (what [impl.clang] mangles for it in a requires-clause);
       false when it is no such alias */
    bool constraint_partial_member_alias(
        Optional<sema::Declared> member_class_declared, TokenIndex i,
        QualifiedType &type) const;
    void constraint_rebind(sema::TemplateName t, SyntaxElement written,
                           unsigned depth,
                           Optional<sema::Declared> &rebind_scope,
                           Optional<sema::Class> members);
    bool constraint_type_in(sema::TemplateName t, SyntaxElement written,
                            QualifiedType &type, Optional<sema::Class> members);
    bool constraint_requirement_parameters_in(
        sema::TemplateName t, SyntaxElement list, QualifiedType &function_type,
        OwnedArray<RequirementParameter> &names);
    /* the local parameters of a requires-expression written in t's
       requires-clause ([expr.prim.req]/3): the function type of their
       types, and each of them */
    bool constraint_requirement_parameters(
        sema::TemplateName t, SyntaxElement list, QualifiedType &function_type,
        OwnedArray<RequirementParameter> &names) const;
    /* what token i names, looked up from scope outward (0: none) */
    Optional<sema::Declared> constraint_name(sema::Scope scope,
                                             TokenIndex i) const;
    /* the name a qualifier of a qualified-id written in scope's template
       finds ([basic.lookup.qual]/1: namespaces, types and templates), from
       scope outward, a namespace with its using-directives
       ([namespace.qual]/2) (0: none) */
    sema::Scope constraint_qualifier(sema::Scope scope, uint32_t name) const;
    /* the concept token i names, looked up from scope outward (0: none) */
    Optional<sema::Declared> constraint_concept(sema::Scope scope,
                                                TokenIndex i) const;
    /* the class token i names, looked up from scope outward (0: none) */
    Optional<sema::Class> constraint_class(sema::Scope scope,
                                           TokenIndex i) const;
    /* the class template token i names, looked up from scope outward (0:
       none): Q of Q<args>::name in a requires-clause */
    Optional<sema::Declared> constraint_class_template(sema::Scope scope,
                                                       TokenIndex i) const;
    /* the concept or variable template token i names in namespace ns, as
       ns::v<args> in a requires-clause ([basic.lookup.qual], its inline
       namespaces too; 0: none) */
    Optional<sema::Declared> constraint_member(sema::Scope ns,
                                               TokenIndex i) const;
    /* [abi:mangle.type]: the concept a placeholder type's type-constraint
       names alone (C auto) for the placeholder's constraint position
       (0: with arguments or a qualifier) */
    Optional<sema::Declared> placeholder_concept(uint32_t at) const
    {
        return placeholder_constraints[at - 1].named;
    }
    /* [abi:mangle.function-param]: the position plus one of function
       template t's parameter named by token i (0: none) */
    uint32_t function_parameter_position(sema::TemplateName t,
                                         TokenIndex i) const;
    /* [ext:gnu_library_builtins] whether the name is spelled __builtin_...:
       [lex.name]/3 reserves it to the implementation, so a scope with
       names analysis did not follow does not hide the builtin */
    bool builtin_spelled(uint32_t name) const;
    const char *identifier_text(uint32_t id, size_t *length) const
    {
        return tokens.files.identifiers.spelling(id - 1, length);
    }
    bool is_builtin_type_pack_element(uint32_t name) const;
    uint32_t token_identifier(TokenIndex i) const
    {
        return tokens.identifier(i);
    }
    SourcePosition token_position(TokenIndex i) const
    {
        return tokens.position(i);
    }
    /* where class c is defined, its class-key; no file name if it is not */
    SourcePosition class_definition_position(sema::Class c) const
    {
        if (c.index().index() >= class_definitions.size() ||
            !class_definitions[c])
            return {};
        return tokens.files.position(class_definitions[c]);
    }
    /* whether token i is a name after a :: */
    bool token_is_qualified(TokenIndex i) const;
    /* whether specialization e has internal linkage only from local
       classes or closure types other translation units name too: its
       symbol has its template's linkage (basic/translation-unit.cpp) */
    /* [impl.clang] the closure type of a lambda in a default argument of
       specialization function, of a member function template of a class
       that is no specialization: its definition outside the class gives
       the lambda no parameter scope, numbered when the definition is
       inline (1), else unique to the translation unit (2); 0 for any other
       function */
    uint8_t
    default_argument_closure_context(Optional<sema::Function> function) const;
    bool unit_local(sema::Declared e) const;
    bool unit_local_uncached(sema::Declared e) const;
    bool member_type_unit_local(const Entity &x) const;
    /* unit_local's answers within one outermost query of it,
       argument_unit_local or type_without_external_linkage (each class is
       asked again for every type its specializations' arguments are made
       of: V8's turboshaft reducer stacks): 0 unknown, 1 no, 2 yes */
    mutable OwnedArray<uint8_t> unit_local_memo;
    mutable OwnedArray<sema::Declared> unit_local_touched;
    mutable uint32_t unit_local_depth = 0;
    struct UnitLocalQuery {
        const SemanticAnalysis &analysis;
        explicit UnitLocalQuery(const SemanticAnalysis &a);
        ~UnitLocalQuery();
        UnitLocalQuery(const UnitLocalQuery &) = delete;
        UnitLocalQuery &operator=(const UnitLocalQuery &) = delete;
    };
    bool argument_unit_local(const TemplateArgument &a) const;
    /* [basic.link]/8 (C++14): whether e has no linkage: a block-scope
       entity, a member of a local class, or a specialization with a local
       type among its arguments ([impl.clang] the weakest linkage of its
       arguments); type_names_local_class: whether t is made of one */
    bool entity_without_linkage(sema::Declared e) const;
    bool type_names_local_class(QualifiedType t) const;
    bool type_without_external_linkage(QualifiedType t, bool visible = false,
                                       bool arguments = false) const;
    /* class specialization c's partial specialization's template-id, in its
       own parameters: how many arguments (0: made from no partial
       specialization); and argument i, a type or a value of type `type`
       (false: neither) */
    uint32_t partial_pattern_count(sema::Class c) const;
    bool partial_pattern_argument(sema::Class c, uint32_t i,
                                  QualifiedType &type, bool &is_value,
                                  uint64_t &value) const;
    uint32_t specialization_argument_count(sema::Declared e) const
    {
        return instantiations[entity_table[e].instantiation].argument_count;
    }
    QualifiedType specialization_argument(sema::Declared e, uint32_t i,
                                          uint32_t element = 0) const
    {
        return specialization_template_argument(e, i, element).type;
    }
    bool specialization_type_argument(sema::Declared e, uint32_t i,
                                      QualifiedType &t,
                                      uint32_t element = 0) const
    {
        const TemplateArgument &a =
            specialization_template_argument(e, i, element);
        if (a.kind != TemplateArgument::KindT::Type)
            return false;
        t = a.type;
        return true;
    }
    /* what argument i (or element of its pack) is: a type, a value or
       neither; and a value */
    bool specialization_argument_is_type(sema::Declared e, uint32_t i,
                                         uint32_t element = 0) const
    {
        return specialization_template_argument(e, i, element).kind ==
               TemplateArgument::KindT::Type;
    }
    bool specialization_argument_is_value(sema::Declared e, uint32_t i,
                                          uint32_t element = 0) const
    {
        return specialization_template_argument(e, i, element).kind ==
               TemplateArgument::KindT::Value;
    }
    uint64_t specialization_argument_value(sema::Declared e, uint32_t i,
                                           uint32_t element = 0) const
    {
        return specialization_template_argument(e, i, element).value;
    }
    /* the elements of argument i's pack; 1 and element 0 for another */
    uint32_t specialization_argument_elements(sema::Declared e,
                                              uint32_t i) const
    {
        const TemplateArgument &a = specialization_template_argument(e, i);
        if (a.kind != TemplateArgument::KindT::Pack)
            return 1;
        return a.count;
    }
    bool specialization_argument_is_pack(sema::Declared e, uint32_t i) const
    {
        return specialization_template_argument(e, i).kind ==
               TemplateArgument::KindT::Pack;
    }
    /* whether argument i is a pack's ([temp.variadic]/1): its number of
       elements plus one, 0 if not; element k + 1 of the functions here
       is its k-th */
    uint32_t specialization_pack(sema::Declared e, uint32_t i) const
    {
        const TemplateArgument &a = specialization_template_argument(e, i);
        if (a.kind != TemplateArgument::KindT::Pack)
            return 0;
        return a.count + 1;
    }
    /* [ext:gnu_labels_as_values] the functions that take a label's address */
    OwnedArray<sema::Function> label_address_functions;
    bool takes_label_address(sema::Function f) const
    {
        for (EntityIndex g : label_address_functions)
            if (g == f)
                return true;
        return false;
    }
    /* whether element of argument i is a template's own pack expanded,
       not bound to elements (res<A...> in its own declaration): the
       pack parameter's entity (a type parameter's typedef-name), 0 if
       not */
    EntityIndex specialization_own_pack(sema::Declared e, uint32_t i,
                                        uint32_t element) const
    {
        const TemplateArgument &a =
            specialization_template_argument(e, i, element);
        if (a.kind != TemplateArgument::KindT::Pack || a.count != UINT32_MAX)
            return {};
        return index_of(a.template_entity);
    }
    /* whether the argument is a value (non-type, integral): its
       magnitude, and whether it is negative; or, in a template's own
       declaration, the non-type template-parameter it names (its position
       plus one in parameter) */
    /* an enumerator's value as magnitude; whether it is negative */
    bool enumerator_value(sema::Enumerator e, uint64_t &magnitude) const;
    bool specialization_value(sema::Declared e, uint32_t i, uint64_t &magnitude,
                              bool &negative, uint32_t &parameter,
                              uint32_t element = 0) const;
    /* whether the argument is a value-dependent expression
       (entity::Kind::dependent_value), which is not mangled yet */
    bool signed_literal(QualifiedType t) const;
    /* function f's parameter i's default argument as written, when it is a
       literal (= 0, = false, the pointer literal) or a negated one (= -1): its
       literal_kind, type, value and whether a - is written before it;
       literal_kind::none for any other (or none) */
    struct WrittenDefaultLiteral {
        LiteralKind literal = LiteralKind::None;
        FundamentalType type = FundamentalType::None;
        uint64_t value = 0;
        bool negated = false;
    };
    WrittenDefaultLiteral default_argument_literal(sema::Function f,
                                                   uint32_t i) const;
    bool specialization_parameter_object(sema::Declared e, uint32_t i,
                                         Optional<sema::Declared> &object,
                                         uint32_t element = 0) const;
    bool specialization_dependent_value(sema::Declared e, uint32_t i,
                                        uint32_t element = 0) const;
    /* that argument's entity (an entity::Kind::dependent_value) */
    EntityIndex specialization_entity(sema::Declared e, uint32_t i,
                                      uint32_t element = 0) const
    {
        return index_of(
            specialization_template_argument(e, i, element).template_entity);
    }
    /* whether the function template t's template-parameter at i is a
       non-type one of a dependent type (template <class T, T v>): that
       type, which [abi:mangle.template-arg] mangles after Tn before the
       argument */
    bool dependent_parameter_type(sema::TemplateName t, uint32_t i,
                                  QualifiedType &type) const;
    /* the type-constraint ([temp.param]/1) of the function template t's
       template-parameter at i, a type-parameter, or 0 */
    SyntaxRef parameter_type_constraint(sema::TemplateName t, uint32_t i) const;
    /* whether the argument is a template ([temp.arg.template]/1): the
       class template, or in a template's own declaration the template
       template-parameter it names (also its position plus one in
       parameter) */
    /* whether the argument is an object's or function's address (a
       pointer parameter's) or the object or function (a reference
       parameter's) */
    bool specialization_address(sema::Declared e, uint32_t i,
                                Optional<sema::Declared> &object,
                                bool &reference, uint32_t element = 0) const;
    /* whether entity e is a template template-parameter */
    bool template_template_parameter(sema::Declared e) const;
    bool specialization_template_name(sema::Declared e, uint32_t i,
                                      Optional<sema::Declared> &named,
                                      uint32_t &parameter,
                                      uint32_t element = 0) const;
    /* whether e's argument i is a dependent template-name, T::template TT
       ([temp.dep.type]/9): member is its dependent member type */
    bool specialization_dependent_template_name(sema::Declared e, uint32_t i,
                                                TypeIndex &member,
                                                uint32_t element = 0) const;

  private:
    const TemplateArgument &
    specialization_template_argument(sema::Declared e, uint32_t i,
                                     uint32_t element = 0) const
    {
        const InstantiationRecord &x =
            instantiations[entity_table[e].instantiation];
        const TemplateArgument &a = template_arguments[x.first_argument + i];
        if (!element)
            return a;
        return pack_arguments[a.value + element - 1];
    }

  public:
    /* [over.best.ics]/1: "An implicit conversion sequence is a sequence of
       conversions used to convert an argument in a function call to the
       type of the corresponding parameter of the function being called":
       what [over.ics.rank] compares of one */
    struct ConversionSequence {
        enum class Form : uint8_t {
            /* no implicit conversion sequence: the candidate is not
               viable ([over.match.viable]/3) */
            Bad,
            Standard,
            UserDefined,
            Ellipsis,
            /* one analysis cannot tell (a class it did not follow) */
            Unknown,
        };
        Form kind = Form::Bad;
        /* [over.ics.scs]/3: the rank of the standard conversion sequence
           (a user-defined one's second): 0 Exact Match, 1 Promotion, 2
           Conversion; 3, a scalar to a vector's lanes
           ([ext:clang_ext_vector_type]) */
        uint8_t rank = 0;
        /* the identity conversion: none but lvalue transformations
           ([over.ics.rank]/3.2.1) */
        bool identity = true;
        /* [conv.bool] from a pointer ([over.ics.rank]/4.1) */
        bool pointer_to_bool = false;
        /* [ext:gnu_vector_size] [impl.clang] a conversion between vector
           types: of the same element type and count (compatible), or a lax
           one between integer vectors of one size */
        enum class VectorConversion : uint8_t { None, Compatible, Lax };
        VectorConversion vector = VectorConversion::None;
        /* [over.ics.rank]/3.1: a list-initialization sequence, and whether
           it converts to std::initializer_list<X> */
        bool from_list = false;
        bool to_initializer_list = false;
        /* [over.ics.list]/6: a list to an array, whose bound /3.1.2 (C++20,
           CWG1307) ranks: the array type and the list's element count */
        bool to_array = false;
        /* [diff.lex]/3: a string literal to char* (clang's extension since
           C++11): a function that needs one is worse than any viable
           function that needs none ([impl.clang]) */
        bool string_literal_to_char_pointer = false;
        /* to cv void* ([over.ics.rank]/4.4.1) */
        bool to_void_pointer = false;
        /* ... with a qualification adjustment after it: the pointee's
           cv-qualifiers are fewer than void's ([over.ics.rank]/3.2.1) */
        bool qualification_after = false;
        /* [conv.prom]/4: an enumeration with a fixed underlying type to it
           ([over.ics.rank]/4.2) */
        bool to_underlying = false;
        /* a reference binding ([over.ics.ref]): to an rvalue reference, to
           an rvalue (a temporary too), to a function lvalue; of the
           implicit object parameter ([over.match.funcs]/4) */
        bool reference = false, rvalue_reference = false, binds_rvalue = false,
             function_lvalue = false, implicit_object = false;
        /* the implicit object parameter of a static member function, which
           "is considered to match any object" ([over.match.funcs]/4) */
        bool any_object = false;
        /* an unknown sequence that is, if the candidate is viable, a
           user-defined conversion sequence (never a standard one): the
           class converted from is unrelated to the parameter's and has
           conversion functions analysis does not follow */
        bool user_defined_if_viable = false;
        /* [over.best.ics]/10: an ambiguous conversion sequence */
        bool ambiguous = false;
        /* a derived-to-base conversion whose base class is ambiguous */
        bool ambiguous_base = false;
        /* the type converted to: the parameter's, or the type a
           reference refers to */
        QualifiedType target;
        /* a derived-to-base Conversion ([over.best.ics]/6, [conv.ptr]/3):
           its classes */
        Optional<sema::Class> base_from, base_to;
        /* a user-defined conversion sequence: the converting constructor
           ([over.ics.user]/1) */
        EntityIndex function = 0;
        QualifiedType list_array;
        uint32_t list_elements = 0;
    };
    /* [over.match.funcs]: a candidate function, or (function 0) the
       implicitly-declared copy constructor of the class constructed,
       whose type is type */
    struct OverloadCandidate {
        Optional<sema::Function> function;
        QualifiedType type;
        /* [over.match.oper]/3: a member candidate among non-member ones:
           the first argument is its implied object argument, the rest
           its parameters' */
        bool member = false;
        /* [over.match.oper]/3.4: a rewritten candidate (an operator== for
           x != y or y == x), and one synthesized with the order of its two
           parameters reversed */
        bool rewritten = false, reversed = false;
        /* a function template specialization: its template
           (function_templates' index plus one), for [over.match.best]/2.4
           and 2.5 */
        TemplateRef template_index;
        /* an operator declared after the template, which only
           argument-dependent lookup for a dependent expression finds
           ([temp.dep.candidate]/1) */
        bool late = false;
        /* [over.built]: a built-in operator (no function), one whose operands
           are contextually converted to bool, or a surrogate call function
           ([over.call.object]/2) */
        enum class Builtin : uint8_t {
            None,
            Operator,
            ContextualBool,
            Surrogate,
        };
        Builtin builtin = Builtin::None;
        /* a conversion function (member): the standard conversion sequence
           from its return type to the destination type
           ([over.match.best]/2.2) */
        ConversionSequence second;
    };

  private:
    /* [temp.deduct]/8: "Invalid types and expressions can result in a
       deduction failure only in the immediate context": what a
       substitution issued and made, taken back when it failed there */
    struct SubstitutionMark {
        size_t messages = 0, errors = 0, warnings = 0, fatals = 0;
        size_t expressions = 0, uses = 0;
        uint32_t failures = 0;
    };
    SubstitutionMark mark_substitution() const;
    /* false (nothing undone) when the failure is not the substitution's */
    bool undo_substitution(const SubstitutionMark &m);
    /* run fn in a substitution context: rolls back an immediate IllFormed
       result (setting ok = false, returning WellFormed), while propagating
       hard errors (undo_substitution returning false) and NotSupported */
    template <typename F> AnalysisResult try_substitution(F &&fn, bool &ok)
    {
        ok = false;
        SubstitutionMark mark = mark_substitution();
        substituting++;
        AnalysisResult r = fn();
        substituting--;
        if (r == AnalysisResult::IllFormed && undo_substitution(mark))
            return AnalysisResult::WellFormed;
        ok = r == AnalysisResult::WellFormed;
        return r;
    }
    /* run fn under substituting++ and always roll back the substitution mark */
    template <typename F> void probe_substitution(F &&fn)
    {
        SubstitutionMark mark = mark_substitution();
        substituting++;
        fn();
        substituting--;
        undo_substitution(mark);
    }
    /* run fn in an unevaluated substitution context */
    template <typename F> AnalysisResult try_unevaluated(F &&fn, bool &ok)
    {
        unevaluated++;
        AnalysisResult r = try_substitution(static_cast<F &&>(fn), ok);
        unevaluated--;
        return r;
    }
    void remove_hidden_assignments(sema::Class c,
                                   OwnedArray<sema::Function> &members) const;
    /* [over.match.oper] (P2468R2): whether c's operator== is a rewrite
       target with a first operand of type first_operand */
    bool rewrite_target(const OverloadCandidate &c,
                        QualifiedType first_operand);
    /* [temp.over]/1: the specializations of the templates in group
       whose deduction from the call's arguments succeeds, appended to
       candidates; with first_arguments, where each one's deduced
       arguments start in all */
    /* specified: template arguments already analysed, put before what
       is deduced (as written's are) */
    /* [temp.over]/1: the member function templates named held, as member
       candidates (member-template.cpp) */
    /* conditions: evaluate an explicit-specifier's condition (in the scope
       of the template-parameters), else skip it */
    AnalysisResult constructor_specifiers(SyntaxRef seq, Specified &s,
                                          bool conditions = true);
    AnalysisResult constructor_template_declarator(SyntaxRef definition,
                                                   SyntaxElement d,
                                                   QualifiedType &type,
                                                   DeclaratorMeaning &m);
    AnalysisResult constructor_template_candidates(
        SyntaxRef n, sema::Class c,
        CheckedSpan<const ExpressionMeaning> arguments, bool copy,
        OwnedArray<OverloadCandidate> &candidates,
        Optional<OwnedArray<uint32_t> &> first_arguments = {},
        Optional<OwnedArray<TemplateArgument> &> all = {});
    void function_candidates(
        const OwnedArray<sema::Function> &functions, bool member,
        OwnedArray<OverloadCandidate> &candidates,
        Optional<OwnedArray<uint32_t> &> first_arguments = {}) const;
    AnalysisResult member_template_candidates(
        SyntaxRef n, sema::Declared held, bool with_object,
        CheckedSpan<const ExpressionMeaning> arguments,
        OwnedArray<OverloadCandidate> &candidates,
        Optional<OwnedArray<uint32_t> &> first_arguments = {},
        Optional<OwnedArray<TemplateArgument> &> all = {},
        Optional<const OwnedArray<SyntaxElement> &> written = {},
        SyntaxRef written_at = 0);
    QualifiedType throwing_function_pointer(QualifiedType a);
    QualifiedType with_non_throwing(QualifiedType t, bool non_throwing);
    AnalysisResult allocation_template_form(SyntaxRef n,
                                            const DeclaratorMeaning &m,
                                            QualifiedType type,
                                            const char *subclause);
    /* the matching deallocation function in matched (0: none) */
    AnalysisResult
    placement_deallocation(SyntaxRef n, sema::Function allocation,
                           CheckedSpan<const ExpressionMeaning> placement,
                           sema::Scope scope, bool array,
                           Optional<sema::Declared> &matched);
    AnalysisResult template_candidates(
        SyntaxRef n, const OwnedArray<TemplateRef> &group,
        CheckedSpan<const ExpressionMeaning> meanings,
        OwnedArray<OverloadCandidate> &candidates,
        Optional<OwnedArray<uint32_t> &> first_arguments = {},
        Optional<OwnedArray<TemplateArgument> &> all = {},
        Optional<const OwnedArray<SyntaxElement> &> written = {},
        SyntaxRef written_at = 0,
        Optional<const OwnedArray<TemplateArgument> &> specified = {},
        Optional<const OwnedArray<bool> &> written_expansion = {},
        Optional<const QualifiedType &> target_function = {});
    /* [over.over]/3 with [temp.deduct.funcaddr]: the expression e, a
       template-id (qualified or not) of function templates not called,
       initializing a target of function type ft: the one specialization
       whose type is ft, then e analysed naming it; handled false when e
       is no such template-id */
    AnalysisResult template_id_for_target(SyntaxElement e, QualifiedType ft,
                                          ExpressionMeaning &m, bool &handled);
    /* a call's template-id naming several function templates: its
       template-arguments as written, checked against each template by
       template_candidates ([temp.over]/1), from template_callee_parts to
       template_call */
    OwnedArray<SyntaxElement> overloaded_written;
    OwnedArray<bool> overloaded_written_expansion;
    SyntaxRef overloaded_written_at = 0;
    /* a call's callee that names no function template found by lookup
       but is followed by <: template_callee_parts may leave its function
       templates to argument-dependent lookup ([temp.names]/2) */
    bool adl_template_calls = false, adl_template_found = false;
    /* [temp.inst]/2: class template specializations naming the class
       currently being defined (defining_class) in its member-specification
       are left incomplete until defining_class finishes its layout */
    struct DeferredClassInstantiation {
        Optional<sema::Scope> owner;
        SyntaxRef at = 0;
        uint32_t index = 0;
        Optional<sema::Declared> specialization;
    };
    OwnedArray<DeferredClassInstantiation> deferred_class_instantiations;
    /* [temp.inst]/2: member classes of specializations that cannot be
       defined with them (a template argument still being defined, or a
       member of the specialization's own type), declared only: each
       defined where it must be complete (complete_member_class), else at
       the specialization's end if it then can be */
    struct DeferredMemberClass {
        Optional<sema::Declared> member;
        SyntaxRef specifier = 0;
        SyntaxRef declaration = 0;
    };
    OwnedArray<DeferredMemberClass> deferred_member_classes;
    /* the member class whose deferred definition is being instantiated
       (define_deferred_member_class): its own member classes are
       deferred in turn ([temp.inst]/2) */
    Optional<sema::Declared> deferred_member_defining;
    /* the member classes whose deferred definition was ill-formed (no
       refusal in it): a use that needs them complete is ill-formed */
    OwnedArray<sema::Class> ill_formed_member_classes;
    bool argument_being_defined(sema::Class specialization) const;
    bool define_deferred_member_class(sema::Class c, bool required = false);
    bool specializes_with_member_class(SyntaxRef specifier,
                                       sema::Class c) const;
    /* instantiate_class choosing the definition of a specialization */
    struct ClassMatching {
        TemplateRef class_template;
        CheckedSpan<const TemplateArgument> arguments;
    };
    OwnedArray<ClassMatching> class_matchings;
    /* the concept-ids whose satisfaction is being decided
       ([temp.constr.atomic]/3), the concept where class_template is */
    OwnedArray<ClassMatching> concepts_in_progress;
    /* [temp.constr.atomic]/3: where set, the next template_id_arguments
       keeps going past an argument whose substitution fails (taken back,
       a placeholder) and marks its position here: the concept-id's atomic
       constraints that use that parameter are not satisfied, the others
       are checked (concept_id) */
    Optional<OwnedArray<bool> &> failed_arguments;
    /* the parameters of concepts bound to such an argument, in scope */
    OwnedArray<sema::Declared> invalid_parameters;
    bool mentions_invalid_parameter(SyntaxElement e);
    /* the tokens of the atomic constraint being checked: a concept-id that
       is all of it (not an operand of ! or ==) is its own normal form */
    TokenIndex atom_first = 0, atom_end = 0;
    bool concept_id_is_atom(SyntaxRef n) const;
    struct ClassMatchingScope {
        OwnedArray<ClassMatching> &list;
        ClassMatchingScope(OwnedArray<ClassMatching> &l, TemplateRef t,
                           CheckedSpan<const TemplateArgument> a)
            : list(l)
        {
            list.append(ClassMatching{.class_template = t, .arguments = a});
        }
        ~ClassMatchingScope()
        {
            list.resize(list.size() - 1);
        }
    };
    uint32_t require_complete_class = 0;
    /* an explicit instantiation directive is being analysed: the
       specialization it names is defined ([temp.explicit]/10), not named */
    bool explicit_instantiating = false;
    /* a nested-name-specifier's simple-template-id is being analysed: its
       template-arguments are only named (template_id_arguments) */
    bool nested_template_id = false;
    /* deduce_type matches a function declaration's type to a function
       template's ([temp.deduct.decl]) */
    bool matching_declaration = false;
    /* deduce_type orders function templates by their types, one of whose
       noexcept-specifiers is value-dependent: it is not compared */
    bool ordering_dependent_noexcept = false;
    /* deduce_type matches the target type of an address of an overloaded
       function ([temp.deduct.funcaddr]): T&& takes an lvalue reference
       as T = U&, as an explicit specialization's declaration does */
    bool matching_funcaddr = false;
    bool member_return_type = false;
    /* [over.best.ics]: the argument a converted to the type of a parameter;
       user-defined conversions considered unless [over.best.ics]/4 says
       not */
    ConversionSequence implicit_conversion_sequence(const ExpressionMeaning &a,
                                                    QualifiedType parameter,
                                                    bool user_defined);
    ConversionSequence standard_conversion_sequence(const ExpressionMeaning &a,
                                                    QualifiedType to);
    ConversionSequence reference_sequence(const ExpressionMeaning &a,
                                          QualifiedType reference,
                                          bool user_defined);
    /* a class whose constructor templates take no argument of the class type
       `from` and that value category, in a lookup from that horizon */
    struct RefusedConversion {
        EntityIndex to;
        QualifiedType from;
        ValueCategory category = ValueCategory{};
        TokenIndex horizon;
        bool operator==(const RefusedConversion &) const = default;
    };
    /* ... as judged since entity_table.visible_changes was that */
    OwnedArray<RefusedConversion> refused_conversions;
    uint32_t refused_conversions_at = 0;
    AnalysisResult
    converting_specializations(const ExpressionMeaning &a, sema::Class to,
                               OwnedArray<OverloadCandidate> &specializations);
    /* user-defined-conversion.cpp */
    bool
    conversion_function_candidates(const ExpressionMeaning &a, QualifiedType to,
                                   bool direct,
                                   OwnedArray<OverloadCandidate> &candidates);
    bool converting_constructor_candidates(
        const ExpressionMeaning &a, sema::Class c,
        OwnedArray<OverloadCandidate> &candidates);
    ConversionSequence
    chosen_conversion(const ExpressionMeaning &a, QualifiedType to,
                      const OwnedArray<OverloadCandidate> &candidates);
    ConversionSequence user_defined_conversion(const ExpressionMeaning &a,
                                               QualifiedType to, bool direct);
    ConversionSequence class_sequence(const ExpressionMeaning &a,
                                      QualifiedType to, bool user_defined);
    /* [over.match.funcs]/4-5: the object expression to the implicit object
       parameter of the member function f */
    ConversionSequence object_sequence(const ExpressionMeaning &object,
                                       sema::Function f) const;
    /* whether a conversion function template of c may be a candidate of a
       copy-initialization: not declared explicit */
    bool implicit_conversion_template(sema::Declared held);
    /* whether class c or a base class of it declares a conversion
       function ([class.conv.fct]/4: "Conversion functions are
       inherited") */
    bool has_conversion_functions(sema::Class c) const;
    /* [basic.type.qualifier]/3: t's cv-qualifiers, an array's being its
       elements' */
    Qualifiers qualifiers_of(QualifiedType t) const;
    /* whether the class s has a non-explicit conversion function that may
       yield the class t or one derived from it ([over.match.copy]/1.2) */
    bool has_implicit_conversion_functions(sema::Class c) const;
    /* ... a base class of c does */
    bool base_has_conversion_functions(sema::Class c) const;
    bool converts_to_non_class(sema::Class c, bool explicit_counts);
    /* builtin-candidates.cpp: [over.built], [over.call.object]/2 */
    struct BuiltinOperand;
    void add_builtin_types(const ExpressionMeaning &value,
                           BuiltinOperand &types);
    AnalysisResult builtin_operand(SyntaxRef n, const ExpressionMeaning &m,
                                   BuiltinOperand &types);
    void add_builtin_candidate(QualifiedType first, QualifiedType second,
                               OwnedArray<OverloadCandidate> &candidates,
                               OverloadCandidate::Builtin builtin =
                                   OverloadCandidate::Builtin::Operator);
    void unary_builtin_candidates(PreprocessingOpOrPunc op, bool postfix,
                                  const BuiltinOperand &operand,
                                  OwnedArray<OverloadCandidate> &candidates);
    OwnedArray<QualifiedType>
    builtin_pointer_types(const BuiltinOperand &left,
                          const BuiltinOperand &right);
    void same_type_builtin_candidates(
        PreprocessingOpOrPunc op, const BuiltinOperand &left,
        const BuiltinOperand &right, OwnedArray<OverloadCandidate> &candidates);
    void binary_builtin_candidates(PreprocessingOpOrPunc op,
                                   const BuiltinOperand &left,
                                   const BuiltinOperand &right,
                                   OwnedArray<OverloadCandidate> &candidates);
    AnalysisResult
    builtin_candidates(SyntaxRef n, PreprocessingOpOrPunc op, bool postfix,
                       const OwnedArray<ExpressionMeaning> &operands,
                       OwnedArray<OverloadCandidate> &candidates);
    AnalysisResult
    surrogate_candidates(SyntaxRef n, sema::Class c,
                         OwnedArray<OverloadCandidate> &candidates);
    AnalysisResult convert_for_builtin(SyntaxRef n, const OverloadCandidate &c,
                                       OwnedArray<ExpressionMeaning> &operands);
    /* the first conversion function class c itself declares (the others
       follow by next_overload), 0 if none */
    Optional<sema::Declared> own_conversion_functions(sema::Class c) const;
    bool friend_conversion_known(Optional<sema::Class> k) const;
    bool conversion_ignores_value_category(sema::Class c) const;
    /* [class.conv.fct]/4, [over.match.conv]/1: the conversion functions of
       class c and of its bases that no conversion function to the same type
       in a nearer class hides, appended to out; false when one is a
       template, which analysis does not follow */
    bool visible_conversion_functions(
        sema::Class c, OwnedArray<sema::Function> &out,
        Optional<OwnedArray<sema::Declared> &> templates = {});
    /* (implicit_only: [over.match.copy]/1.2, [over.match.ref]/1.1 a
       copy-initialization's, whose explicit templates are no candidates
       and are not deduced) */
    /* [temp.deduct.conv]/6: A with the pointer levels' cv-qualifiers P's */
    QualifiedType qualification_deduced_argument(QualifiedType p,
                                                 QualifiedType a);
    bool deduce_conversion_templates(
        const OwnedArray<sema::Declared> &conv_templates, QualifiedType to,
        OwnedArray<sema::Function> &candidates, bool implicit_only = false);
    /* conversion function template g is declared explicit (not
       explicit(bool)) */
    bool conversion_template_explicit(TemplateRef g);
    /* the value a call of the conversion function f gives: its type and
       value category ([expr.call]/14) */
    ExpressionMeaning conversion_function_result(sema::Function f) const;
    /* the conversion-function-id that is the declarator-id of the
       member-declaration or function-definition n, 0 if none */
    SyntaxRef conversion_function_id_of(SyntaxRef n) const;
    AnalysisResult qualified_conversion_type(SyntaxRef declaration,
                                             SyntaxRef conversion,
                                             QualifiedType &type);
    /* the conversion function of class c the definition declared, 0 if
       none */
    Optional<sema::Function>
    conversion_function_declared_by(sema::Class c, SyntaxRef definition);
    /* [over.match.conv]: the conversion function that converts the object
       m (of class type) to the type to, a type that is no class; 0 when
       none does, with ambiguous or unknown (analysis cannot tell) set */
    Optional<sema::Function>
    conversion_function_for(const ExpressionMeaning &m, QualifiedType to,
                            bool direct, bool &ambiguous, bool &unknown);
    /* [over.ics.rank]: less than 0 when a is the better conversion
       sequence, more than 0 when b is, 0 when neither is */
    int compare_conversions(const ConversionSequence &a,
                            const ConversionSequence &b) const;
    /* the sequence of a list's single element */
    ConversionSequence list_element_sequence(SyntaxElement clause,
                                             uint32_t pack, QualifiedType to);
    /* [over.ics.list]/10 */
    ConversionSequence list_scalar_sequence(SyntaxElement list,
                                            QualifiedType to);
    /* [dcl.init.list]/3.9: whether the list's one element is an lvalue of
       the type to (cv aside), which an rvalue reference to to cannot bind */
    bool list_element_is_lvalue_of(SyntaxElement list, QualifiedType to);
    /* [over.ics.list]/5, /6: the worst conversion of an element */
    ConversionSequence
    list_elements_sequence(const OwnedArray<SyntaxElement> &clauses,
                           const OwnedArray<uint32_t> &packs,
                           QualifiedType element, bool user_defined,
                           Optional<const ExpressionMeaning &> known);
    /* [over.ics.list]/6 */
    ConversionSequence
    list_array_sequence(SyntaxElement list, QualifiedType array,
                        bool user_defined,
                        Optional<const ExpressionMeaning &> known = {});
    int compare_standard_conversions(const ConversionSequence &a,
                                     const ConversionSequence &b) const;
    bool exact_function(const OwnedArray<OverloadCandidate> &candidates,
                        CheckedSpan<const ExpressionMeaning> arguments);
    bool exact_constructor(
        const OwnedArray<OverloadCandidate> &candidates,
        const OwnedArray<ExpressionMeaning> &arguments,
        Optional<const OwnedArray<SyntaxElement> &> written) const;
    /* [over.match.viable], [over.match.best]: the best viable function of
       the candidates for the arguments (and the object expression of a
       member function call, or none): its index; ill-formed when there is
       no unique one; user_defined false: no argument converts by a
       user-defined conversion ([over.best.ics]/4) */
    /* class/constructor.cpp */
    AnalysisResult best_viable_function(
        SyntaxRef at, const OwnedArray<OverloadCandidate> &candidates,
        Optional<const ExpressionMeaning &> object,
        const OwnedArray<ExpressionMeaning> &arguments, size_t &chosen,
        Optional<bool &> none_viable = {}, bool user_defined = true,
        Optional<const OwnedArray<SyntaxElement> &> written_arguments = {},
        Optional<sema::Class> list_class = {});
    AnalysisResult ranked_function(
        SyntaxRef at, const OwnedArray<OverloadCandidate> &candidates,
        Optional<const ExpressionMeaning &> object,
        const OwnedArray<ExpressionMeaning> &arguments, size_t &chosen,
        Optional<bool &> none_viable, bool user_defined,
        Optional<const OwnedArray<SyntaxElement> &> written_arguments,
        Optional<sema::Class> list_class);
    /* inside a question of the compiler's own */
    mutable unsigned querying = 0;
    /* a question of the compiler's own, for the scope it is made in */
    class QueryScope
    {
      public:
        explicit QueryScope(const SemanticAnalysis &analysis)
            : analysis(analysis)
        {
            analysis.querying++;
        }
        ~QueryScope()
        {
            analysis.querying--;
        }
        QueryScope(const QueryScope &) = delete;
        QueryScope &operator=(const QueryScope &) = delete;

      private:
        const SemanticAnalysis &analysis;
    };
    /* whether the braced-init-list list converts to the class x with no
       user-defined conversion ([over.ics.list]) */
    bool list_is_identity(SyntaxElement list, sema::Declared x_declared);
    /* the functions of the overload set whose first is e
       (entity::next_overload), each once, added to out */
    void overload_set(Optional<sema::Function> e,
                      OwnedArray<sema::Function> &out) const;
    /* [temp.dep.candidate]/1: e, a function of space, declared first after
       the template instantiated */
    bool declared_past_horizon(sema::Function e, sema::Scope space) const;
    /* the namespace whose functions declared after the template are late
       candidates (overload_candidate::late) of the call being resolved */
    Optional<sema::Scope> late_candidates_in;
    /* [over.call.func]: the token of the name a call's postfix-expression
       is, and the call's callee f made the best viable function of the
       set (its implied object argument's address object, 0 if none) */
    TokenIndex callee_name(SyntaxElement c) const;
    /* [dcl.fct.def.delete]: whether a function-body is = delete ;, the
       function f so defined by the definition n, and (ill-formed) a
       reference to f if it is deleted */
    bool explicit_body(SyntaxElement body, StandardKeyword k) const;
    bool deleted_body(SyntaxElement body) const;
    AnalysisResult deleted_definition(SyntaxRef n, sema::Function f);
    /* a use of an entity declared unavailable (clang: "'f' is unavailable") */
    AnalysisResult unavailable_use(TokenIndex at, sema::Declared e);
    /* [impl.clang] clang's diagnose_if(condition, message, type): written
       in a declarator (diagnose_if_attribute), analysed once the function
       is declared (diagnose_if_declared) with its parameters in scope
       (parameters: their entities, 0 for an unnamed one), and evaluated at
       its calls (diagnose_if_call) */
    struct DiagnoseIfCondition {
        TokenIndex at = 0;
        SyntaxElement source;
        SemanticIndex condition;
        TokenIndex message = 0;
        bool error = false;
        sema::Function function;
        uint32_t first_parameter = 0, parameter_count = 0;
    };
    OwnedArray<DiagnoseIfCondition> pending_diagnose_ifs;
    OwnedArray<DiagnoseIfCondition> diagnose_ifs;
    OwnedArray<Optional<sema::Declared>> diagnose_if_parameters;
    /* [ext:gnu_attributes] the conditions of constructors that are not
       constant true, written, analysed and keeping their parameters as
       diagnose_if's are; condition 0 where analysis could not */
    OwnedArray<DiagnoseIfCondition> pending_enable_ifs;
    OwnedArray<DiagnoseIfCondition> enable_ifs_by_call;
    /* chain, where not null, has the condition's mangling added */
    bool analyse_with_parameters(SyntaxRef declaration, DiagnoseIfCondition &d,
                                 sema::Function e, Optional<uint32_t &> chain);
    /* while the terms of a condition on parameters are made: the first of
       its parameters in diagnose_if_parameters and their count */
    uint32_t condition_first_parameter = 0, condition_parameter_count = 0;
    AnalysisResult enable_if_call_terms(SyntaxElement e);
    void enable_if_declared(SyntaxRef declaration, sema::Function e);
    bool constant_true_condition(SyntaxRef at, SyntaxElement condition);
    /* whether the conditions of the constructor f hold for the arguments,
       converted to the parameter types of function */
    ConditionAnswer
    enable_if_answer(SyntaxRef at, sema::Function f, QualifiedType function,
                     const OwnedArray<ExpressionMeaning> &arguments);
    bool plain_string_token(TokenIndex t, OwnedBuffer &text) const;
    /* [ext:clang_ptrauth_vtable_pointer] */
    bool ptrauth_vtable_attribute(SyntaxElement a) const;
    bool ptrauth_vtable_specifier(SyntaxElement c) const;
    void attributes_of(SyntaxElement c, OwnedArray<SyntaxElement> &out) const;
    AnalysisResult ptrauth_vtable_attributes(SyntaxElement c, uint32_t &count);
    AnalysisResult ptrauth_vtable_arguments(SyntaxElement a);
    AnalysisResult ptrauth_vtable_class(SyntaxRef n, sema::Class c);
    AnalysisResult diagnose_if_attribute(SyntaxRef at, SyntaxElement a,
                                         uint32_t count);
    /* ... the function e declared by declaration, with its parameters in
       function_parameters */
    void diagnose_if_declared(SyntaxRef declaration, sema::Function e);
    AnalysisResult diagnose_if_call(TokenIndex at, sema::Function f,
                                    const SemanticIndex *arguments,
                                    size_t count);
    AnalysisResult deleted_use(TokenIndex at, sema::Function f);
    AnalysisResult explicit_object_call(
        SyntaxRef n, ExpressionMeaning &f, SemanticIndex object,
        const OwnedArray<sema::Function> &set,
        const OwnedArray<SyntaxElement> &arguments,
        OwnedArray<ExpressionMeaning> &early, ExpressionMeaning &m);
    AnalysisResult resolve_call(SyntaxRef n,
                                const OwnedArray<SyntaxElement> &arguments,
                                OwnedArray<ExpressionMeaning> &early,
                                const OwnedArray<sema::Function> &set,
                                SemanticIndex object, ExpressionMeaning &f);
    /* the token of the name of a function being called whose overload set
       overload resolution chooses from ([over.call.func]); 0 elsewhere,
       where a name of an overload set is [over.over]'s */
    TokenIndex overloaded_callee = 0;
    /* the call overloaded_callee names has arguments: argument-dependent
       lookup ([basic.lookup.argdep]/1) applies to its name */
    bool callee_has_arguments = false;
    /* a declaration of the translation unit was not parsed: the names it
       declares are unknown, so no name is known to be undeclared */
    bool declaration_not_parsed_seen = false;
    /* ... their tokens [first, end): what one of them may declare */
    struct UnparsedRange {
        TokenIndex first, end;
        /* the scope it appears in */
        Optional<sema::Scope> scope;
        /* its syntax error was reported and nothing in it is unparsed */
        bool erroneous = false;
        /* the declaration (a refusal of a name it may declare is held by
           it, last_unsupported_held_by_unparsed) */
        SyntaxRef node;
    };
    OwnedArray<UnparsedRange> unparsed_declarations;
    /* [temp.inst]/1: the member-declarations of the specialization being
       instantiated that were ill-formed with an error reported
       (class_specifier); a name only they may declare is a follow-on */
    OwnedArray<UnparsedRange> ill_formed_instantiated_members;
    /* whether a declaration not parsed may declare the name: it spells the
       identifier, or it may bring in names it does not spell (a using-directive
       or using-declaration, a namespace) */
    bool unparsed_may_declare(uint32_t name) const;
    /* ... one a lookup from here can see: of a namespace enclosing the
       current scope, of one of spaces (a call's associated namespaces), of
       one a using-directive nominates, or of no namespace */
    bool
    unparsed_may_declare_visible(uint32_t name,
                                 const OwnedArray<sema::Scope> &spaces) const;
    /* ... one that may declare it as a member of nominated (a qualified
       name's namespace or class) */
    bool unparsed_may_declare_in(uint32_t name, sema::Scope nominated) const;
    bool unparsed_scope_reaches(sema::Scope scope, sema::Scope target) const;
    /* every declaration not parsed that may declare the name is in error
       (UnparsedRange::erroneous), and one of them spells it */
    bool unparsed_declarers_in_error(uint32_t name) const;
    /* whether an ill_formed_instantiated_members' range may declare it */
    bool ill_formed_member_may_declare(uint32_t name) const;
    /* a function definition or template-declaration was refused: an
       out-of-line definition among them may be any function's, so none is
       known to be undefined ([expr.const]/5.3) */
    bool definition_refused_seen = false;
    /* the token of the expression analysed or evaluated now: whether a
       floating-point pragma is in effect there (floating_pragma_here) */
    TokenIndex floating_at;
    SourceFiles::FloatingRoundingMode floating_pragma_here();
    /* implicit_member_access is converting `this` for a member: a qualified
       name such as D1::f converts it to D1 first ([expr.prim.id.qual]/2),
       which that path does not follow, so a base reached ambiguously from
       the class of this is not an error there */
    bool implicit_member_object = false;
    /* [expr.unary.op]/4: the qualified-id that is the operand of an
       explicit & (not in parentheses), whose non-static member is a
       pointer to member; 0 elsewhere */
    SyntaxRef member_pointer_operand = 0;
    /* [expr.unary.op]/3.2: the glvalue m as the prvalue of its address */
    void address_of_glvalue(TokenIndex at, ExpressionMeaning &m);
    /* [expr.unary.op]/3.1: &C::m, of the non-static member e named at t */
    AnalysisResult address_of_bit_field(TokenIndex t);
    AnalysisResult member_pointer_constant(TokenIndex t,
                                           sema::FieldOrFunction e,
                                           ExpressionMeaning &m,
                                           sema::Class naming = {});
    /* [expr.call]: the call of the function f (whose type is function_type;
       a member function's object's address object, member the function)
       with the arguments, those analysed so far in early: m */
    AnalysisResult call_with(SyntaxRef n, ExpressionMeaning &f,
                             QualifiedType function_type, SemanticIndex object,
                             Optional<sema::Function> member,
                             const OwnedArray<SyntaxElement> &arguments,
                             const OwnedArray<ExpressionMeaning> &early,
                             ExpressionMeaning &m,
                             bool operator_expression = false);
    /* [expr.call]: the call of the function f, named at the token at
       (but not by its name: a literal operator, an allocation function),
       with the analysed arguments, each initialized as its parameter: m */
    AnalysisResult call_function(SyntaxRef n, TokenIndex at, sema::Function f,
                                 const OwnedArray<ExpressionMeaning> &arguments,
                                 ExpressionMeaning &m);
    /* [over.over]: the expression e analysed for the target type target:
       a name of an overload set (perhaps in parentheses, after &) as the
       function whose type the target's function type is; others as
       expression() does */
    AnalysisResult target_expression(SyntaxElement e, QualifiedType target,
                                     ExpressionMeaning &m);
    /* (its cases, apart: nested instantiations recurse through it) */
    QualifiedType converting_function_type(SyntaxElement e,
                                           QualifiedType target);
    AnalysisResult
    function_target_expression(SyntaxElement e, QualifiedType ft,
                               Optional<sema::Class> member_class,
                               ExpressionMeaning &m);
    /* the functions and function templates (function_templates' index plus
       one) a name denotes without arguments ([over.over]/1) */
    struct FunctionSet {
        TokenIndex at = 0;
        OwnedArray<sema::Function> functions;
        OwnedArray<TemplateRef> templates;
    };
    bool function_set_at(TokenIndex at, FunctionSet &out);
    bool named_function_set(SyntaxElement e, FunctionSet &out);
    /* [basic.lookup.argdep]/2: a template-id argument naming function
       templates: the types whose associated entities it adds (each
       template's function type, its type template arguments); at, the
       template-name's token; false if it names none */
    bool template_id_argument_types(SyntaxElement e,
                                    OwnedArray<QualifiedType> &types,
                                    TokenIndex &at, bool &one_specialization);
    /* ... that f names in the namespace or class c (entity 0: the global
       namespace) */
    bool global_function_set(SyntaxElement id, FunctionSet &out);
    bool scoped_function_set(Optional<sema::Declared> c_declared, TokenIndex at,
                             FunctionSet &out);
    /* ... that N::f names, N the identifier at token qualifier */
    sema::Declared named_scope(sema::Declared e) const;
    bool qualified_function_set(TokenIndex qualifier, TokenIndex at,
                                FunctionSet &out);
    /* ... that A::B::f names: the plain names before it, outermost first */
    bool qualifier_chain_function_set(const TokenIndex *names, size_t count,
                                      TokenIndex at, FunctionSet &out);
    /* the token before at is a :: after a name */
    bool is_scope_operator_before(TokenIndex at) const;
    /* an operand that is such a name, kept as the overload set it is
       (m.overload_name); false if it is none */
    bool overload_set_operand(SyntaxElement e, ExpressionMeaning &m);
    /* [over.over]/1-5: the function of the set whose type is ft (the
       function type of the target): none, one (a function, or a function
       template and the arguments deduced, [temp.deduct.funcaddr]) or
       unknown (the reason, a subclause label, in why) */
    enum class SetSelection : uint8_t { None, One, Unknown, Ambiguous };
    AnalysisResult select_for_target(SyntaxRef at, const FunctionSet &set,
                                     QualifiedType ft, SetSelection &how,
                                     Optional<sema::Declared> &function,
                                     TemplateRef &template_index,
                                     OwnedArray<TemplateArgument> &deduced,
                                     const char *&why,
                                     Optional<sema::Class> member_class = {});
    /* the function type FT of the target of a function pointer, function
       reference, pointer to member function or function type */
    bool function_target(QualifiedType target, QualifiedType &ft,
                         Optional<Optional<sema::Class> &> member_class = {});
    /* [over.ics.scs]: the overload set a converted to the parameter */
    ConversionSequence overload_set_sequence(const ExpressionMeaning &a,
                                             QualifiedType parameter,
                                             bool user_defined);
    /* [temp.deduct.funcaddr]/1: the arguments of a function template
       deduced from the type of the function whose address is taken */
    AnalysisResult
    deduce_from_overload_set(SyntaxRef at, QualifiedType p,
                             const ExpressionMeaning &argument,
                             OwnedArray<TemplateArgument> &values,
                             OwnedArray<bool> &set, Optional<bool &> failed);
    AnalysisResult deduce_from_function_type(
        SyntaxRef at, TemplateRef function_template, QualifiedType target,
        OwnedArray<TemplateArgument> &deduced, bool &failed,
        Optional<const OwnedArray<TemplateArgument> &> explicit_arguments = {},
        Optional<bool &> placeholder_return = {});
    AnalysisResult
    arguments_without_deduction(SyntaxRef at, TemplateRef function_template,
                                OwnedArray<TemplateArgument> &arguments,
                                bool &failed, bool among_others = false);
    /* ... the token of that name and the function chosen, which
       named_entity takes it for (0 elsewhere) */
    TokenIndex overload_target_token = 0;
    /* the class a qualified name's nested-name-specifier nominated when it
       is no plain name (a specialization, S<int>::f) and the name is an
       overload set kept as its token (qualified_id): function_set_at finds
       the set there, the tokens before the name being no identifier */
    struct OverloadQualifier {
        TokenIndex at;
        Optional<sema::Scope> scope;
    };
    OwnedArray<OverloadQualifier> overload_qualifiers;
    EntityIndex overload_target_choice = 0;
    /* ---- [over.oper] operator functions (operator-function.cpp) ---- */
    /* the name of the operator function of op, as an identifier number
       (operator+ for both forms of +, [over.unary]/2) */
    uint32_t operator_name(PreprocessingOpOrPunc op) const;
    /* operator_name's identifiers by operator (0: not yet made) */
    mutable OwnedArray<uint32_t> operator_names;
    void name_operator_declarator(SyntaxElement d);
    void name_operator_function(OperatorFunctionId f);
    /* operator followed by the spelling rest, as an identifier number (no
       identifier is spelt so) */
    uint32_t operator_identifier(const char *rest, size_t length) const;
    /* [class.conv.fct]: the name every conversion function has here (its
       type tells them apart), and the conversion-type-id's type */
    uint32_t conversion_function_name() const;
    mutable uint32_t conversion_function_identifier = 0;
    AnalysisResult conversion_type(SyntaxRef id, QualifiedType &type);
    AnalysisResult implicit_conversion_function(SyntaxElement e,
                                                ExpressionMeaning &m);
    /* [class.conv.fct]: a member-declaration whose declarator-id is a
       conversion-function-id, in class c */
    AnalysisResult conversion_function_member(sema::Class c, SyntaxRef n,
                                              SyntaxRef id, Access access,
                                              OwnedArray<SyntaxRef> &bodies);
    /* [over.match.conv]: the conversion function of m's class that converts
       it to to (0 when none does); the call in m */
    Analysed<bool> conversion_function_call(SyntaxRef at, ExpressionMeaning &m,
                                            QualifiedType to, bool direct);
    /* ... the conversion function f chosen: m becomes its call */
    AnalysisResult call_conversion_function(SyntaxRef at, ExpressionMeaning &m,
                                            sema::Function f, bool direct);
    /* the operator-function-id node id as a declarator-id */
    AnalysisResult operator_function_id(OperatorFunctionId id,
                                        DeclaratorMeaning &m);
    /* [over.oper]/7-10: the rules of the declaration n of operator
       function f */
    AnalysisResult operator_function_declaration(SyntaxRef n, sema::Function f);
    /* [basic.stc.dynamic.allocation]/1, [basic.stc.dynamic.deallocation]/1-3,
       [class.free]/1: the rules of the declaration n of the allocation or
       deallocation function f */
    AnalysisResult invalid_allocation_function(sema::Function f, SyntaxRef n,
                                               const char *rule,
                                               const char *subclause);
    AnalysisResult allocation_function_declaration(SyntaxRef n,
                                                   sema::Function f);
    /* the name of an allocation or deallocation function */
    uint32_t allocation_function_name(AllocationFunction kind) const;
    /* [basic.stc.dynamic]/2: the global allocation and deallocation
       functions implicitly declared, declared once */
    void implicit_allocation_functions();
    bool allocation_functions_declared = false;
    void declare_implicit_allocation_function(AllocationFunction kind,
                                              QualifiedType result,
                                              const QualifiedType *parameters,
                                              uint32_t count);
    void implicit_aligned_allocation_functions();
    bool align_val_type(QualifiedType &type);
    bool aligned_allocation_declared = false;
    /* the declarations of allocation and deallocation functions analysed;
       when the translation unit spells operator new or operator delete
       more often, a function lookup misses may be the one a call would
       choose (allocation_names_spelled) */
    uint32_t allocation_declarations_analysed = 0;
    /* [expr.new]/11, [expr.delete]/9: the functions named kind found in
       class c (0: none; in_class) or else in the global scope;
       class_complete: at c's closing }, whose members (and its bases') are
       all analysed */
    AnalysisResult
    allocation_functions(SyntaxRef n, AllocationFunction kind,
                         Optional<sema::Class> c,
                         OwnedArray<sema::Function> &set, bool &in_class,
                         bool class_complete = false,
                         Optional<Optional<sema::Declared> &> templates = {});

    /* [expr.new] and [expr.delete]: the expressions */
    AnalysisResult new_expression(NewExpression n, ExpressionMeaning &m);
    AnalysisResult delete_expression(DeleteExpression n, ExpressionMeaning &m);
    AnalysisResult throw_expression(ThrowExpression n, ExpressionMeaning &m);
    /* what selects the usual deallocation function ([expr.delete]/9-11):
       ::delete, delete[], a complete class, an array cookie, an
       over-aligned type, a destructor's definition, an incomplete type
       (only the unsized function) */
    enum class Deallocation : uint8_t {
        Global = 1,
        Array = 2,
        ClassComplete = 4,
        Cookie = 8,
        OverAligned = 16,
        AtDefinition = 32,
        UnsizedOnly = 64,
        /* no suitable function is no error: function stays 0 (a failed
           lookup, an ambiguity, still is) */
        NoneIsFine = 128,
    };
    using DeallocationLookup = Flags<Deallocation>;
    AnalysisResult usual_deallocation(SyntaxRef n, Optional<sema::Class> c,
                                      DeallocationLookup how,
                                      Optional<sema::Declared> &function,
                                      bool &sized);
    /* [abi:array-cookies]: the size of the cookie before an array of
       element (of class c, 0 if none) that a new[] or delete[] (::delete[]
       when global) gives, 0 if none */
    AnalysisResult array_cookie(SyntaxRef n, Optional<sema::Class> c,
                                QualifiedType element, bool global,
                                uint64_t &cookie);
    /* the type of the new-type-id n ([expr.new]/1), the expression of the
       first bound of its noptr-new-declarator if any (bound) */
    AnalysisResult new_type_id(NewTypeId n, QualifiedType &type,
                               SyntaxElement &bound);
    /* a declaration analysis did not follow may declare an operator
       function (hold_names): what an operator means is not known */
    bool operators_held = false;
    /* the operator symbols of the operator-function-ids those declarations
       spell (operator&: Ampersand), and whether one of them spells none
       this records (operator new, an alternative token, a refused id) */
    OwnedArray<PreprocessingOpOrPunc> operators_held_symbols;
    bool operators_held_any = false;
    /* whether operator op may have an operator function in a declaration
       not analysed */
    bool operator_may_be_held(PreprocessingOpOrPunc op) const;
    /* one of the declarations that hold operators is not in error (no rules
       yet, or unparsed): a refusal for them follows no error */
    bool operators_held_unknown = false;
    /* the declaration that held them first (operators_held_at is in it) */
    SyntaxRef operators_holder = 0;
    /* the last class definition was kept complete though a member
       function body was ill-formed ([class.mem]/6) */
    bool class_kept_ill_formed = false;
    /* ... every class kept so: a member it declared may be missing */
    OwnedArray<sema::Class> classes_kept_ill_formed;
    /* hold_names runs for an ill-formed declaration: a function it
       redeclares stays known */
    bool hold_ill_formed = false;
    /* the declaration declaration() analyses now, which a recoverable
       error is recorded on (none, or a specialization is
       analysed: its errors are the template's, judged where it is
       defined) */
    Optional<AnalysedDeclaration &> analysing;
    /* the first operator keyword of such a declaration (0: none), which a
       refused operator's detail names */
    TokenIndex operators_held_at = 0;
    /* [class.copy.assign]/1: f is a copy assignment operator of class c */
    bool copy_assignment_operator(sema::Declared f, sema::Class c) const;
    /* [class.copy.assign]/3: f is a move assignment operator of class c
       (class/implicit-assignment.cpp) */
    bool move_assignment_operator(sema::Declared f, sema::Class c) const;
    /* ---- [over.literal] literal operators (literal-operator.cpp) ---- */
    /* the name of the literal operator of the literal suffix identifier
       suffix, as an identifier number */
    uint32_t literal_operator_name(const char *suffix, size_t length);
    /* the literal-operator-id node id as a declarator-id */
    AnalysisResult literal_operator_id(LiteralOperatorId id,
                                       DeclaratorMeaning &m);
    /* [over.literal]/2-6: the rules of the declaration n of literal
       operator f */
    AnalysisResult literal_operator_declaration(SyntaxRef n,
                                                sema::FunctionOrVariable f);
    /* [lex.ext]: the user-defined-literal t as its literal operator's call */
    AnalysisResult user_defined_literal(TokenIndex t, ExpressionMeaning &m);
    AnalysisResult floating_literal_call(TokenIndex t, const char *s,
                                         size_t length, sema::Function chosen,
                                         ExpressionMeaning &m);
    /* [over.match.oper]: the operator op applied to the analysed operands
       (their syntax, for the call), at the token at: handled when an
       operator function is chosen (m its call), not when the operator is
       the built-in one.  postfix: a++ or a--, whose operator function has
       a second parameter of type int */
    AnalysisResult overloaded_operator(SyntaxRef n, TokenIndex at,
                                       PreprocessingOpOrPunc op, bool postfix,
                                       const OwnedArray<SyntaxElement> &syntax,
                                       OwnedArray<ExpressionMeaning> &operands,
                                       bool &handled, ExpressionMeaning &m);
    /* ... of one operand (its syntax s): the operand becomes the operator
       function's call when one is chosen (handled) */
    AnalysisResult unary_operator_function(SyntaxRef n, TokenIndex at,
                                           PreprocessingOpOrPunc op,
                                           bool postfix, SyntaxElement s,
                                           ExpressionMeaning &operand,
                                           bool &handled);
    /* ... of two: m the call when one is chosen (handled) */
    AnalysisResult binary_operator_function(
        SyntaxRef n, TokenIndex at, PreprocessingOpOrPunc op,
        SyntaxElement left_syntax, ExpressionMeaning &left,
        SyntaxElement right_syntax, ExpressionMeaning &right, bool &handled,
        ExpressionMeaning &m);
    /* the initialization of type from the analysed expression m */
    Analysed<InitializedValue> initialize_with(SyntaxRef at,
                                               ExpressionMeaning &m,
                                               QualifiedType type,
                                               InitForm form);
    AnalysisResult same_type_copy(SyntaxRef at, ExpressionMeaning &m,
                                  QualifiedType type, Constness evaluation,
                                  InitializedValue &result);
    AnalysisResult vector_initialization(SyntaxRef at, ExpressionMeaning &m,
                                         QualifiedType type,
                                         InitializedValue &result);
    uint64_t vector_value_bytes(QualifiedType type) const;
    /* [ext:gnu_vector_size] node, a call that returns one scalar in every
       lane of the vector type: m, that vector as a constant; false when
       it is not such a call */
    bool splat_call_value(SyntaxRef at, SemanticIndex node, QualifiedType type,
                          InitializedValue &m);
    /* the vector type whose every lane is v, as a constant */
    void splat_constant(SyntaxRef at, QualifiedType to, QualifiedType element,
                        const ConstantValue &v, InitializedValue &result);
    AnalysisResult vector_splat(SyntaxRef at, ExpressionMeaning &m,
                                QualifiedType to);
    void vector_converted(ExpressionMeaning &m, QualifiedType to,
                          ConversionKind kind);
    AnalysisResult reference_initialization(SyntaxRef at, ExpressionMeaning &m,
                                            QualifiedType type,
                                            InitializedValue &result);
    AnalysisResult class_initialization(SyntaxRef at, ExpressionMeaning &m,
                                        QualifiedType type, bool direct,
                                        InitializedValue &result);
    AnalysisResult elided_copy_default_arguments(SyntaxRef at, sema::Class c);
    AnalysisResult scalar_initialization(SyntaxRef at, ExpressionMeaning &m,
                                         QualifiedType type, InitForm form,
                                         InitializedValue &result);
    /* the same where failure is no error: ok false, what it issued taken
       back ([temp.deduct]/8) */
    AnalysisResult try_initialization(SyntaxRef n, ExpressionMeaning &a,
                                      QualifiedType type, InitForm form,
                                      InitializedValue &made, bool &ok);
    /* a declarator and its initializer (none if !initialized), as in an
       init-declarator or a condition; supplied, if not null, is an
       initializer analysed already ("= E", [stmt.ranged]/1; init none) */
    AnalysisResult
    declare_with_initializer(SyntaxRef declaration, SyntaxElement d,
                             SyntaxElement init, bool initialized,
                             const Specified &s, bool definition,
                             Optional<const ExpressionMeaning &> supplied = {});

    const SyntaxTree &tree;
    TokenStream &tokens;
    const Parser &syntax_parser;
    DiagnosticConsumer &diagnostics;
    SyntaxContext syntax_cx;
    SyntaxScope syntax_scope{syntax_cx};
};

template <>
inline constexpr bool is_flag_enum<SemanticAnalysis::CastKind> = true;
/* ---- the Itanium C++ ABI (abi/itanium/) ---- */

/* [abi:class-types]: the layout of class c at its closing }, from its
   bases (class_bases) and non-static data members (class_members) in
   declaration order: each one's entity::offset (a bit-field's bit_offset
   too), and the class's size, data_size and alignment.  "", or the
   subclause whose rules a part of the layout needs that are not written
   yet: the class then has no layout, and stays incomplete */
const char *itanium_class_layout(SemanticAnalysis &analysis, sema::Class c);

/* Microsoft x64 ordinary record layout. Unsupported constructs return false;
   the result is cleared and analysis's Itanium layout is not modified. */
struct MicrosoftLayoutMember {
    EntityIndex entity;
    uint64_t offset = 0;
    /* a bit-field's first bit, from the class's start */
    uint64_t bit_offset = 0;
    bool bit_field = false;
};
struct MicrosoftLayout {
    uint64_t size = 0;
    uint32_t alignment = 1;
    /* nothing but zero-sized members: size is the alignment, but a base
       subobject of it takes no bytes */
    bool zero_sized = false;
    OwnedArray<MicrosoftLayoutMember> members;
};
bool microsoft_class_layout(sema::Class index, MicrosoftLayout &out);
/* [msvc.layout.memptr] the size and alignment of a pointer to member type
   on the Microsoft ABI (by its class's inheritance model), false if the
   class has a virtual base or is incomplete */
bool microsoft_member_pointer_layout(QualifiedType t, uint64_t &size,
                                     uint32_t &alignment);
/* Apply a supported Microsoft layout to analysis, or return the missing rule. */
const char *microsoft_class_layout_apply(SemanticAnalysis &analysis,
                                         sema::Class index);

/* [msvc.rtti] the decorated name a type descriptor holds for a type that
   is thrown or caught (without the leading "."), or false */
bool microsoft_type_encoding(const SemanticAnalysis &analysis,
                             TokenStream &tokens, QualifiedType t,
                             common::Buffer *out);

/* Microsoft x64 name, or false for an unsupported production. */
bool microsoft_symbol_name(const SemanticAnalysis &analysis,
                           TokenStream &tokens, EntityIndex e,
                           common::Buffer *out);

/* [abi:mangling]: the symbol of entity e, a function or a variable,
   appended to out: its mangled name, or its identifier where the ABI does
   not mangle it; false if the name needs rules not written yet (out may
   have a part of it).  A constructor's or destructor's variant
   ([abi:mangling-special-ctor-dtor]): 1 the complete object's, 2 the base
   object's */
bool itanium_symbol_name(const SemanticAnalysis &analysis,
                         const Preprocessor &pp, EntityIndex e,
                         common::Buffer *out, int variant = 2);
/* the same; when it is false, why: the first construct the mangler has no
   rule for and the part of the symbol it is in */
bool itanium_symbol_name(const SemanticAnalysis &analysis,
                         const Preprocessor &pp, EntityIndex e,
                         common::Buffer *out, int variant, common::Buffer *why);
/* [abi:mangling-special-temporaries]: the symbol of the index-th
   lifetime-extended temporary of variable e (from 0): GR <object name>
   [<seq-id>] _, the first without a seq-id, the next 0, 1, ... */
bool itanium_reference_temporary_name(const SemanticAnalysis &analysis,
                                      const Preprocessor &pp, EntityIndex e,
                                      uint32_t index, common::Buffer *out);
/* [abi:mangling-special-vtables]: type t's std::type_info object (what 0:
   _ZTI <type>), its name string (1: _ZTS <type>) or the characters of that
   string (2: <type>) */
bool itanium_typeinfo_name(const SemanticAnalysis &analysis,
                           const Preprocessor &pp, TypeIndex t, int what,
                           common::Buffer *out);
/* [abi:mangling-special-vtables]: the symbol of class c's virtual table
   (_ZTV <type>) */
bool itanium_vtable_name(const SemanticAnalysis &analysis,
                         const Preprocessor &pp, sema::Class c,
                         common::Buffer *out);
/* its VTT's (_ZTT <type>, [abi:vtable-ctor-vtt]) and the construction
   virtual table of its base at offset (_ZTC <type> <offset> _ <base>) */
bool itanium_vtt_name(const SemanticAnalysis &analysis, const Preprocessor &pp,
                      sema::Class c, common::Buffer *out);
bool itanium_construction_vtable_name(const SemanticAnalysis &analysis,
                                      const Preprocessor &pp, sema::Class c,
                                      uint64_t offset, sema::Class base,
                                      common::Buffer *out);
/* [abi:mangling-special-guards]: the guard variable of variable e's
   initialization (_ZGV <encoding>) */
bool itanium_guard_variable_name(const SemanticAnalysis &analysis,
                                 const Preprocessor &pp, EntityIndex e,
                                 common::Buffer *out);
/* [abi:mangling-special-thunks]: a this-adjusting thunk of function f (a
   constructor's or destructor's variant as itanium_symbol_name's), by
   adjustment and, for a virtual one, the vcall offset's offset (0: none):
   _ZTh <adjustment> _ or _ZTv <adjustment> _ <vcall> _, then f's
   encoding; a covariant one (result: what it adds to f's result) _ZTc,
   the this call offset and h <result> _ */
bool itanium_thunk_name(const SemanticAnalysis &analysis,
                        const Preprocessor &pp, sema::Function f, int variant,
                        int64_t adjustment, int64_t vcall, int64_t result,
                        common::Buffer *out);
/* [abi:rtti-layout]: the virtual table of the run-time library's
   std::type_info class __cxxabiv1::NAME (_ZTVN10__cxxabiv1 ... E) */
void itanium_runtime_vtable_name(const SemanticAnalysis &analysis,
                                 const Preprocessor &pp, const char *name,
                                 common::Buffer *out);

/* The C++ ABI of the target ([abi:mangling], [msvc.function]): the names of
   the symbols a translation unit defines or refers to, Itanium's or, for a
   Microsoft target, Microsoft's.  The emitter asks this and never an ABI's
   mangler.  A name the Microsoft ABI has no rule for yet is Itanium's (the
   Microsoft ABI's virtual tables, run-time type information, guards and
   thunks differ in structure as well as in name: doc/PLAN-msvc.md); each such
   place is marked "no Microsoft rule" in abi/names/names.cpp. */
struct AbiNames {
    const SemanticAnalysis &analysis;
    TokenStream &tokens;

    /* entity e's symbol; a constructor's or destructor's variant: 1 the
       complete object's, 2 the base object's; when false, why */
    bool symbol(sema::Declared e, common::Buffer *out, int variant,
                common::Buffer *why) const;
    bool symbol(sema::Declared e, common::Buffer *out, int variant) const;
    /* the symbol of a thread-local's wrapper or initializer function is a
       prefix and this name */
    bool thread_wrapper_symbol(sema::Declared e, common::Buffer *out) const;
    bool reference_temporary(sema::Declared e, uint32_t index,
                             common::Buffer *out) const;
    /* type t's type_info object (0), its name string (1) or that string's
       characters (2) */
    bool typeinfo(TypeIndex t, int what, common::Buffer *out) const;
    bool vtable(sema::Class c, common::Buffer *out) const;
    bool vtt(sema::Class c, common::Buffer *out) const;
    bool construction_vtable(sema::Class c, uint64_t offset, sema::Class base,
                             common::Buffer *out) const;
    bool guard_variable(sema::Declared e, common::Buffer *out) const;
    bool thunk(sema::Function f, int variant, int64_t adjustment, int64_t vcall,
               int64_t result, common::Buffer *out) const;
    /* the virtual table of the run-time library's class NAME */
    void runtime_vtable(const char *name, common::Buffer *out) const;
};

} // namespace cplusplus

/* the handles, a header per kind of declaration, complete wherever the
   analysis is */
#include "frontend/cplusplus/sema/declared.h"
#include "frontend/cplusplus/sema/scope.h"
#include "frontend/cplusplus/sema/function.h"
#include "frontend/cplusplus/sema/variable.h"
#include "frontend/cplusplus/sema/field.h"
#include "frontend/cplusplus/sema/typedef.h"
#include "frontend/cplusplus/sema/namespace.h"
#include "frontend/cplusplus/sema/enumerator.h"
#include "frontend/cplusplus/sema/structured-binding.h"
#include "frontend/cplusplus/sema/pack.h"
#include "frontend/cplusplus/sema/dependent.h"
#include "frontend/cplusplus/sema/template.h"
#include "frontend/cplusplus/sema/specialization.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/sema/enum.h"
#include "frontend/cplusplus/sema/compound.h"
#include "frontend/cplusplus/sema/pair.h"
#include "frontend/cplusplus/sema/handle-functions.h"

#endif