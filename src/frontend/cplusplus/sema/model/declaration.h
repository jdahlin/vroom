/*
 * declaration.h: [basic.pre], [dcl.pre] the semantic model's declared
 * entities (doc/PLAN-sema.md): the base of each entity's class.  One
 * Declaration stands for the entity all its declarations declare.
 */
#pragma once

#include "handle.h"
#include "name.h"
#include "location.h"

namespace cplusplus::sema
{

class Class;
class Context;
class DataMember;
class Property;
struct MemberAssertion;
struct BaseUsing;
struct DependentFriend;
class Enumeration;
class Enumerator;
class Function;
class Specialization;
class Namespace;
class Scope;
class Template;
class Type;
enum class TemplateParameterKind : uint8_t;
struct TemplateArgument;
struct TemplateParameter;
class Variable;

/* [temp.param]: where a template-parameter is: `depth` the number of
   template-heads enclosing its own, `index` its place in its own
   ([temp.param]/1's order); the identity a parameter keeps after its name
   is gone (a redeclaration may rename it, [temp.over.link]/6) */
struct TemplateParameterPosition {
    uint16_t depth = 0;
    uint16_t index = 0;
    /* [temp.variadic]/1: of a template parameter pack */
    bool pack = false;
    constexpr uint32_t packed() const
    {
        return uint32_t{depth} << 16 | uint32_t{pack} << 15 | index;
    }
    static constexpr TemplateParameterPosition unpacked(uint32_t packed)
    {
        return {.depth = static_cast<uint16_t>(packed >> 16),
                .index = static_cast<uint16_t>(packed & 0x7fff),
                .pack = (packed >> 15 & 1) != 0};
    }
    friend constexpr bool operator==(TemplateParameterPosition,
                                     TemplateParameterPosition) = default;
};

/* [basic.pre]/3: the kinds of entity the model declares so far */
enum class DeclarationKind : uint8_t {
    Function,          /* [dcl.fct] */
    Variable,          /* [basic.pre]/6 */
    Namespace,         /* [basic.namespace] */
    Template,          /* [temp.pre] */
    Class,             /* [class.pre] */
    DataMember,        /* [class.mem]: a non-static data member */
    TemplateParameter, /* [temp.param] */
    TypeAlias,         /* [dcl.typedef]: a typedef-name */
    Enumeration,       /* [dcl.enum] */
    Enumerator,        /* [dcl.enum]/2 */
    /* [namespace.udecl]/1, [enum.udecl]/2: a name a using-declarator or a
       using-enum-declaration introduces into a scope, for another
       declaration; lookup finds that declaration, and it is no member of
       the scope's list */
    Using,
    /* [dcl.pre]/6: a class template's static_assert whose condition
       depends on its parameters: declares nothing, and is checked in each
       specialization */
    StaticAssert,
    /* [namespace.udecl]: a class template's using-declarator of a base
       class, looked up again in each specialization */
    BaseUsing,
    /* [temp.friend]: a class template's friend declaration its arguments
       decide: declares nothing, and is made again in each specialization */
    Friend,
    /* [ext:microsoft_declspec]: a __declspec(property) member, a name for
       its get= and put= functions; no object's */
    Property,
    /* [ext:clang_using_declarator_attributes]: a using_if_exists
       using-declarator that names nothing: a name of the scope, which
       lookup finds and no use may name */
    UnresolvedUsing,
};

/* [class.access]/1: a member's access */
enum class MemberAccess : uint8_t {
    Public = 1,
    Protected = 2,
    Private = 4,
};

/* [ext:gnu_attributes] preserve_most, preserve_all, preserve_none (whose
   callee keeps the frame pointer only and takes other registers) and arm64's
   aarch64_vector_pcs (AAPCS64's variant for vector functions, whose callee
   keeps all of v8 to v23): a function type's
   calling convention (the callee keeps more registers), which clang makes
   part of the type ([abi:mangling]: the Itanium ABI does not encode it) */
enum class CallingConvention : uint8_t {
    Standard,
    PreserveMost,
    PreserveAll,
    Arm64Vector,
    PreserveNone,
};

/* the attribute clang spells it with (none for the standard one) */
constexpr const char *convention_attribute(CallingConvention convention)
{
    constexpr std::array<const char *, 5> spellings = {
        "", "preserve_most", "preserve_all", "aarch64_vector_pcs",
        "preserve_none"};
    return spellings[static_cast<size_t>(convention)];
}

/* [ext:gnu_attributes]: a symbol's ELF visibility */
enum class SymbolVisibility : uint8_t { Unsaid, Default, Hidden, Protected };

/* [ext:gnu_attributes] tls_model: how a thread_local variable's address is
   computed, each stronger than the one before */
enum class ThreadModel : uint8_t {
    Unsaid,
    GlobalDynamic,
    LocalDynamic,
    InitialExec,
    LocalExec,
};

/* [ext:gnu_attributes] which bit-fields of a class share a unit: any (gcc_struct),
   or only those whose types have the same size, as Microsoft's compiler does
   (ms_struct); unsaid, as the target does */
enum class BitFieldUnits : uint8_t { Unsaid, Any, SameSize };

/* [cpp.pragma] #pragma vtordisp(N): which virtual bases of a class have a
   displacement for the time it is constructed (BaseClass::
   construction_displacement): none that it adds, those whose virtual functions
   it overrides, or all.  Without one it is the second, as Default, which
   replaces an earlier declaration's, or Unsaid */
enum class ConstructionDisplacement : uint8_t {
    Unsaid,
    Default,
    Overridden,
    Never,
    Always,
};

/* [ext:gnu_attributes]: what an attribute without a value asks of the code
   generator, or of the calls of a function: bits of
   SymbolAttributes::requests */
enum class SymbolRequest : uint16_t {
    /* no call of it is inlined (noinline, noipa) */
    Noinline = 1,
    /* ... and no call in it is made a jump: what vcc has of "no
       optimization" for one function */
    Optnone = 2,
    /* a call of it may return again, as setjmp's */
    ReturnsTwice = 4,
    /* a call of it is never a jump; no call in it is */
    NotTailCalled = 8,
    DisableTailCalls = 16,
    /* no canary under -fstack-protector */
    NoStackProtector = 32,
    /* error, warning: a diagnostic of each call that is left */
    CallDiagnosed = 64,
    /* --gc-sections keeps it (a function or variable) */
    Retain = 128,
    /* Windows: defined in a DLL */
    Imported = 256,
    /* exclude_from_explicit_instantiation: an explicit instantiation of
       its class leaves it implicit (a class's too) */
    Excluded = 512,
    /* no hooks under -finstrument-functions */
    NoInstrument = 1024,
    /* uninitialized: a local variable -ftrivial-auto-var-init leaves alone */
    Uninitialized = 2048,
    /* unavailable: a use of it is ill-formed */
    Unavailable = 4096,
    /* [ext:gnu_attributes]: a variable's destructor is not run at exit */
    NoDestroy = 8192,
    /* [ext:gnu_attributes]: as static */
    InternalLinkage = 16384,
    /* require_constant_initialization: a variable's, as constinit */
    ConstantInitialization = 32768,
};
/* those only a function takes */
inline constexpr uint16_t function_requests = static_cast<uint16_t>(
    ~(static_cast<unsigned>(SymbolRequest::Retain) |
      static_cast<unsigned>(SymbolRequest::Imported) |
      static_cast<unsigned>(SymbolRequest::Excluded) |
      static_cast<unsigned>(SymbolRequest::Unavailable) |
      static_cast<unsigned>(SymbolRequest::Uninitialized) |
      static_cast<unsigned>(SymbolRequest::NoDestroy) |
      static_cast<unsigned>(SymbolRequest::InternalLinkage) |
      static_cast<unsigned>(SymbolRequest::ConstantInitialization)));

/* [ext:gnu_attributes] aligned of a typedef-name: the alignment of what is
   declared through the name where it is not the type's own (0: it is);
   of a templated one, the value-dependent expression */
struct AliasAlignment {
    uint32_t bytes = 0;
    Optional<ExpressionIndex> dependent;
    explicit operator bool() const
    {
        return bytes || dependent;
    }
};

/* [ext:gnu_attributes] nodebug: -g says nothing of the entity.  It asks
   nothing of the symbol, and what has none takes it too: attributes that
   differ in this alone are the same */
struct NoDebug {
    bool asked = false;
    friend bool operator==(NoDebug, NoDebug)
    {
        return true;
    }
};

/* what warnings are asked for where the entity is used.  Like NoDebug it asks
   nothing of the symbol, and attributes that differ in this alone are the
   same */
struct UseAdvice {
    /* [dcl.attr.nodiscard]/2: a discarded call, or object of the type, is
       warned of; the spelling is in the warning ([impl.clang]) */
    enum class Discard : uint8_t {
        Unsaid,
        Nodiscard,
        WarnUnusedResult,
        GnuWarnUnusedResult,
        ClangWarnUnusedResult,
    };
    /* [ext:gnu_attributes] pure, const: a call does nothing but return */
    enum class Purity : uint8_t { Unsaid, Pure, Const };
    Discard discard = Discard::Unsaid;
    Purity purity = Purity::Unsaid;
    /* [ext:gnu_attributes] format(printf, M, N) */
    frontend::FormatPlace format;
    Optional<Name> discard_message;
    /* warn_unused: a class whose temporary object, made for nothing, is
       warned of though its constructor may do something */
    bool object = false;
    /* [dcl.attr.unused]/1: "a name or entity is possibly intentionally
       unused" */
    bool maybe_unused = false;
    /* [dcl.attr.deprecated]/1: "names and entities whose use is still allowed,
       but is discouraged for some reason" */
    bool deprecated = false;
    Optional<Name> deprecated_message;
    /* [ext:gnu_attributes] noreturn, of a variable or member: a call through
       the pointer (clang: a part of its type) */
    bool noreturn = false;

    bool any() const
    {
        return object || noreturn || maybe_unused || deprecated ||
               discard != Discard::Unsaid || purity != Purity::Unsaid ||
               format.format != 0;
    }
    void merge(const UseAdvice &other)
    {
        if (other.discard != Discard::Unsaid) {
            discard = other.discard;
            discard_message = other.discard_message;
        }
        purity = std::max(purity, other.purity);
        if (other.format.format)
            format = other.format;
        object = object || other.object;
        maybe_unused = maybe_unused || other.maybe_unused;
        noreturn = noreturn || other.noreturn;
        if (other.deprecated) {
            deprecated = true;
            deprecated_message = other.deprecated_message;
        }
    }
    friend bool operator==(const UseAdvice &, const UseAdvice &)
    {
        return true;
    }
};

/* [ext:gnu_attributes], [ext:gnu_asm_labels]: what a function's or
   variable's declarations ask of its symbol beyond the standard */
/* [impl.clang] the thread safety attributes of a declaration, a run of the
   context's (LockAttribute); those of the last declaration that has any */
struct LockAttributes {
    uint32_t first = 0;
    uint32_t count = 0;
    void merge(LockAttributes later)
    {
        if (count && first + count == later.first)
            count += later.count;
        /* (those of the declarator were read before the specifiers') */
        else if (later.count && later.first + later.count == first)
            *this = {.first = later.first, .count = later.count + count};
        else if (later.count)
            *this = later;
    }
    /* (they ask nothing of a symbol: no difference between two) */
    friend bool operator==(const LockAttributes &, const LockAttributes &)
    {
        return true;
    }
};

struct SymbolAttributes {
    LockAttributes locks;
    /* __asm__("name"): the symbol's name in place of the mangled one */
    Optional<Name> asm_label;
    /* section("name"): the section it is placed in */
    Optional<Name> section;
    /* error("message"), warning("message") (SymbolRequest::CallDiagnosed):
       what is said of a call that is left, and whether it is a warning */
    Optional<Name> call_message;
    bool call_warned = false;
    /* [ext:clang_wasm_names] import_module("m"), import_name("n"),
       export_name("n"): a function's names outside the module */
    Optional<Name> import_module;
    Optional<Name> import_name;
    Optional<Name> export_name;
    /* alias("symbol"): its symbol is another name of that one */
    Optional<Name> alias_of;
    /* ifunc("symbol"): alias_of is a function that is run when the program is
       loaded and returns the address of this one's code */
    bool is_ifunc = false;
    /* target("features"): the instructions a function's code may use */
    Optional<Name> target;
    /* constructor(N), destructor(N): run before main, after it (0: the
       default priority) */
    uint16_t priority = 0;
    /* init_priority(N): of a variable's dynamic initialization (0: none) */
    uint16_t init_priority = 0;
    bool before_main = false;
    bool after_main = false;
    /* a definition elsewhere may replace it, or there may be none */
    bool weak = false;
    /* weak_import: weak unless it is defined */
    bool weak_import = false;
    /* [ext:microsoft_declspec] selectany: the linker keeps one of its
       definitions */
    bool selectany = false;
    /* emitted though nothing refers to it */
    bool used = false;
    /* its body is for inlining alone, its symbol another unit's */
    bool gnu_inline = false;
    /* its calls are inlined whatever the optimization */
    bool always_inline = false;
    /* naked: its body is assembly alone, with no prologue and no epilogue */
    bool naked = false;
    /* [dcl.inline]: written `inline`, which asks for its calls to be inlined where another function's might not be
       (being defined in a class, constexpr or a template's instance does not) */
    bool inline_written = false;
    /* overloadable: its name is mangled though its linkage is C's */
    bool overloadable = false;
    /* a call of it throws nothing (its type does not say so) */
    bool nothrow = false;
    /* pure: a call of it reads memory at most, const: not even that; its result is all it is for */
    bool pure = false;
    bool const_ = false;
    /* no_sanitize("array-bounds") */
    bool unchecked_bounds = false;
    uint16_t requests = 0;
    NoDebug no_debug;
    UseAdvice advice;
    /* tls_model("NAME"): of a thread_local variable */
    ThreadModel tls_model = ThreadModel::Unsaid;
    /* no_specializations, no_specializations("message"): of a class or
       function template */
    bool no_specializations = false;
    Optional<Name> no_specializations_message;
    /* unavailable("message") */
    Optional<Name> unavailable_message;
    /* [abi:mangle.abi-tag]: abi_tag("tag"): of a class, function,
       variable or inline namespace */
    Optional<Name> abi_tag;
    /* cleanup(f): the function an automatic variable's address is passed
       to as its scope ends */
    Optional<DeclarationIndex> cleanup;
    SymbolVisibility visibility = SymbolVisibility::Unsaid;
    /* type_visibility: of a class's virtual tables and type_info alone */
    SymbolVisibility type_visibility = SymbolVisibility::Unsaid;
    /* [dcl.align], aligned(N): the strictest alignment asked for in bytes
       (0: none; also a class's or data member's), and whether alignas
       asked */
    bool alignas_ = false;
    uint32_t alignment = 0;
    /* ... of a templated entity, the value-dependent one (a BracedList of
       several): its value is each instantiation's */
    Optional<ExpressionIndex> dependent_alignment;
    /* [temp.dep.constexpr]: of a template pattern's bit-field: the width
       it asks, where that depends on a template parameter */
    Optional<ExpressionIndex> dependent_width;
    /* [class.bit]/1: the width a bit-field asks, where that is more than its
       type's (0: it is not) */
    uint32_t declared_width = 0;
    /* packed: a class's or data member's, no padding before the member
       (or members) */
    bool packed = false;
    /* #pragma pack(N) where a class is defined: the most a member is
       aligned to in bytes (0: no limit) */
    uint8_t alignment_limit = 0;
    ConstructionDisplacement displacement = ConstructionDisplacement::Unsaid;
    BitFieldUnits bit_field_units = BitFieldUnits::Unsaid;
    /* [ext:microsoft_declspec] empty_bases: a class's bases of no bytes lie at
       its start */
    bool empty_bases = false;
    /* [ext:microsoft_declspec] uuid("..."): a class's or enumeration's; and
       of the object __uuidof names: the symbol of the GUID's object */
    Optional<Name> guid;
    /* [dcl.attr.nouniqueaddr]: a non-static data member's */
    bool no_unique_address = false;
    /* [ext:gnu_attributes] trivial_abi: a class's, passed by its bytes
       whatever its copies and destructor do */
    bool trivial_abi = false;
    /* [ext:clang_ptrauth_vtable_pointer]: where a class asks for its virtual
       table pointers to be signed */
    Optional<Location> signs_vtable;
    /* [impl.clang] coro_return_type: a class's, that a function returning it
       is a coroutine or has coro_wrapper */
    bool coroutine_return_type = false;
    bool coroutine_wrapper = false;
    /* [ext:clang_nullability] _Nullable after a class-key: the class takes
       a nullability as a pointer does */
    bool nullable = false;
    /* [ext:gnu_attributes] aligned of a typedef-name whose type has another
       alignment: the typedef-name's; of a data member, that of the
       typedef-name its type was written as */
    uint32_t alias_alignment = 0;
    /* ... dependent_alignment is that typedef-name's: its value replaces
       the type's alignment */
    bool dependent_of_alias = false;

    AliasAlignment alias() const
    {
        AliasAlignment named{.bytes = alias_alignment};
        if (dependent_of_alias)
            named.dependent = dependent_alignment;
        return named;
    }
    bool asks(SymbolRequest request) const
    {
        return requests & static_cast<uint16_t>(request);
    }
    void take_back(SymbolRequest request)
    {
        requests &= static_cast<uint16_t>(~static_cast<unsigned>(request));
    }
    /* what a declaration asks of the symbols of a class's members:
       visibility, abi_tag, exclude_from_explicit_instantiation */
    bool has_symbols() const
    {
        return visibility != SymbolVisibility::Unsaid ||
               type_visibility != SymbolVisibility::Unsaid || abi_tag ||
               asks(SymbolRequest::Excluded);
    }
    void inherit_symbols(const SymbolAttributes &other)
    {
        if (other.visibility != SymbolVisibility::Unsaid)
            visibility = other.visibility;
        if (other.type_visibility != SymbolVisibility::Unsaid)
            type_visibility = other.type_visibility;
        if (other.abi_tag)
            abi_tag = other.abi_tag;
        requests |=
            other.requests & static_cast<uint16_t>(SymbolRequest::Excluded);
        advice.merge(other.advice);
    }
    void drop_symbols()
    {
        advice = {};
        visibility = SymbolVisibility::Unsaid;
        type_visibility = SymbolVisibility::Unsaid;
        abi_tag = none_value;
        take_back(SymbolRequest::Excluded);
    }
    /* the attributes of another declaration of the entity added */
    void merge(const SymbolAttributes &other)
    {
        if (other.is_untouched())
            return;
        if (other.asm_label)
            asm_label = other.asm_label;
        if (other.section)
            section = other.section;
        if (other.call_message) {
            call_message = other.call_message;
            call_warned = other.call_warned;
        }
        if (other.import_module)
            import_module = other.import_module;
        if (other.import_name)
            import_name = other.import_name;
        if (other.export_name)
            export_name = other.export_name;
        if (other.alias_of) {
            alias_of = other.alias_of;
            is_ifunc = other.is_ifunc;
        }
        if (other.target)
            target = other.target;
        if (other.priority)
            priority = other.priority;
        if (other.init_priority)
            init_priority = other.init_priority;
        before_main = before_main || other.before_main;
        after_main = after_main || other.after_main;
        weak = weak || other.weak;
        weak_import = weak_import || other.weak_import;
        selectany = selectany || other.selectany;
        used = used || other.used;
        gnu_inline = gnu_inline || other.gnu_inline;
        always_inline = always_inline || other.always_inline;
        naked = naked || other.naked;
        inline_written = inline_written || other.inline_written;
        overloadable = overloadable || other.overloadable;
        nothrow = nothrow || other.nothrow;
        pure = pure || other.pure;
        const_ = const_ || other.const_;
        unchecked_bounds = unchecked_bounds || other.unchecked_bounds;
        no_debug.asked = no_debug.asked || other.no_debug.asked;
        advice.merge(other.advice);
        locks.merge(other.locks);
        requests |= other.requests;
        if (other.tls_model != ThreadModel::Unsaid)
            tls_model = other.tls_model;
        no_specializations = no_specializations || other.no_specializations;
        if (other.no_specializations_message)
            no_specializations_message = other.no_specializations_message;
        if (other.unavailable_message)
            unavailable_message = other.unavailable_message;
        if (other.abi_tag)
            abi_tag = other.abi_tag;
        if (other.cleanup)
            cleanup = other.cleanup;
        if (other.visibility != SymbolVisibility::Unsaid)
            visibility = other.visibility;
        if (other.type_visibility != SymbolVisibility::Unsaid)
            type_visibility = other.type_visibility;
        alignas_ = alignas_ || other.alignas_;
        alignment = std::max(alignment, other.alignment);
        if (other.dependent_alignment)
            dependent_alignment = other.dependent_alignment;
        if (other.dependent_width)
            dependent_width = other.dependent_width;
        if (other.declared_width)
            declared_width = other.declared_width;
        packed = packed || other.packed;
        if (other.alignment_limit)
            alignment_limit = other.alignment_limit;
        if (other.displacement != ConstructionDisplacement::Unsaid)
            displacement = other.displacement;
        if (other.bit_field_units != BitFieldUnits::Unsaid)
            bit_field_units = other.bit_field_units;
        empty_bases = empty_bases || other.empty_bases;
        if (other.guid)
            guid = other.guid;
        no_unique_address = no_unique_address || other.no_unique_address;
        trivial_abi = trivial_abi || other.trivial_abi;
        if (other.signs_vtable)
            signs_vtable = other.signs_vtable;
        coroutine_return_type =
            coroutine_return_type || other.coroutine_return_type;
        coroutine_wrapper = coroutine_wrapper || other.coroutine_wrapper;
        nullable = nullable || other.nullable;
        if (other.alias_alignment)
            alias_alignment = other.alias_alignment;
        dependent_of_alias = dependent_of_alias || other.dependent_of_alias;
    }
    /* what it asks besides a visibility */
    SymbolAttributes without_visibility() const
    {
        SymbolAttributes rest = *this;
        rest.visibility = SymbolVisibility::Unsaid;
        rest.type_visibility = SymbolVisibility::Unsaid;
        return rest;
    }
    /* what it asks besides an alignment and a class's layout */
    SymbolAttributes without_alignment() const
    {
        SymbolAttributes rest = *this;
        rest.alignas_ = false;
        rest.alignment = 0;
        rest.dependent_alignment = none_value;
        rest.packed = false;
        rest.alignment_limit = 0;
        rest.displacement = ConstructionDisplacement::Unsaid;
        rest.bit_field_units = BitFieldUnits::Unsaid;
        rest.empty_bases = false;
        rest.alias_alignment = 0;
        rest.dependent_of_alias = false;
        return rest;
    }
    bool asks_alignment() const
    {
        return alignment || dependent_alignment || packed || alignment_limit ||
               alias_alignment || empty_bases ||
               displacement != ConstructionDisplacement::Unsaid ||
               bit_field_units != BitFieldUnits::Unsaid;
    }
    /* OPTIMIZATION: whether nothing is asked, as of nearly every declaration.
       Of one that was only copied from the default the bytes say so; false:
       something may be asked */
    inline bool is_untouched() const;
    inline bool asks_nothing() const;
    friend bool operator==(const SymbolAttributes &,
                           const SymbolAttributes &) = default;
};

inline constexpr SymbolAttributes no_symbol_attributes{};

inline bool SymbolAttributes::is_untouched() const
{
    static_assert(std::is_trivially_copyable_v<SymbolAttributes>);
    return __builtin_memcmp(this, &no_symbol_attributes, sizeof *this) == 0;
}

inline bool SymbolAttributes::asks_nothing() const
{
    return is_untouched() || *this == no_symbol_attributes;
}

/* [module.unit]: the parts of a translation unit that say what a declaration
   is attached to and whether it may be exported */
enum class ModuleUnitPart : uint8_t {
    Global,         /* no module unit, or its global module fragment */
    Interface,      /* a module interface unit's purview */
    Implementation, /* a module implementation unit's */
    Partition,      /* ... that is a module partition */
    Private,        /* [module.private.frag] */
};

class Declaration : public Handle<DeclarationIndex>
{
    SEMA_HANDLE_OPTIONAL(Declaration)
    Declaration(const Storage &storage, DeclarationIndex record)
        : Handle<DeclarationIndex>(storage, record)
    {
    }
    inline DeclarationKind kind() const;
    /* [basic.pre]/5: the name its declarations introduce */
    inline Name name() const;
    /* the declarator-id of its first declaration */
    Location where() const;
    /* [temp.inst]/3: of a member of a class template specialization (a
       function, variable or member template), the template's member it is
       instantiated from */
    Optional<Declaration> instantiated_from() const;
    /* ... at the end of that: what is no instantiation, itself too */
    Declaration made_from() const;
    /* prefix-fact.h */
    PrefixEntity watched() const;
    void tell_defined_asked() const;
    void tell_undefined_asked() const;
    /* [temp.dep.type]/1: declared in a template's definition: what it is
       is known in an instantiation alone (not of the declarations an
       instantiated body makes) */
    bool is_pattern() const;
    /* [class.local]/1: the class or enumeration of a block that it is, or
       is a member of, directly or not */
    Optional<Declaration> local_type() const;
    /* [basic.def]/2: one of its declarations is a definition */
    bool is_defined() const;
    /* [basic.link]/2.2: of a function or variable, "the entity it denotes
       can be referred to by names from other scopes in the same
       translation unit" alone */
    bool has_internal_linkage() const;
    /* ... declared so by static ([basic.link]/3.1; context/function.cpp) */
    void mark_internal(Context &context) const;
    /* [basic.link]/3: ... by its own declaration (static, or a constant),
       not by the unnamed namespace it is in or the types it is made of */
    bool declared_internal() const;
    /* [module.unit]/7: a namespace's member attached to the named module
       of this translation unit, not to the global module */
    bool is_attached_to_module() const;
    /* [module.interface]/2: its first declaration is exported */
    bool is_exported() const;
    /* [basic.link]/4: ... "and is not exported": its name has module
       linkage */
    bool has_module_linkage() const;
    /* [basic.link]/8: a function of a type without linkage */
    bool is_without_linkage() const;
    void mark_without_linkage(Context &context) const;
    /* [dcl.link]/1: a function or variable declared with C language
       linkage */
    bool has_c_language_linkage() const;
    /* ... whose symbol is its name ([impl.clang]: an operator function's is
       mangled all the same) */
    bool has_c_symbol() const;
    /* [ext:gnu_attributes]: what is asked of a function's or variable's
       symbol */
    SymbolAttributes symbol_attributes() const;
    /* ... where they are kept, for a question that reads a field or two of
       them: good until an entity is given attributes (none: nothing asked) */
    Optional<const SymbolAttributes &> kept_attributes() const;
    /* ... with those of what a function or variable is instantiated from, and
       of a function template specialization's template; its own come last */
    SymbolAttributes attributes_with_patterns() const;
    void merge_attributes_with_patterns(SymbolAttributes &into) const;
    /* ... of it or of what it is instantiated from */
    bool asks(SymbolRequest request) const;
    /* OPTIMIZATION: a variable or data member no attribute is written on,
       made from no template: most names are of one, and its uses need none of
       the checks that look for those, by one look at its record.  (false:
       they are to be made) */
    bool is_plain_variable() const;
    /* ... a function */
    bool is_plain_function() const;
    /* unavailable("message") of it or of what it is instantiated from */
    Optional<Name> unavailable_message() const;
    /* ... and those of what it is instantiated from */
    UseAdvice use_advice() const;
    /* [abi:mangle.abi-tag]: its own tag, or that of the pattern it was
       instantiated from */
    Optional<Name> abi_tag() const;
    /* ... `added` to it (context/function.cpp) */
    /* [ext:gnu_pragmas]: declared at `at`, the visibility #pragma GCC
       visibility gives there, unless a declaration asked for one, it is
       defined already, or it is a class's member that is no type */
    void add_pragma_visibility(Context &context, Location at) const;
    void add_advice(Context &context, const UseAdvice &added) const;
    void add_symbol_attributes(Context &context,
                               const SymbolAttributes &added) const;
    /* [class.access]/1: a class member's access (a member of no class:
       public), and whether an access-specifier gave it ([class.access]/2:
       else the class-key's default) */
    MemberAccess member_access() const;
    bool access_written() const;
    /* [basic.scope.namespace]/1: the declarative region it is a member
       of */
    inline Scope scope() const;
    /* the entity as its own class, when it is of that kind */
    inline Optional<Function> as_function() const;
    inline Optional<Variable> as_variable() const;
    Optional<Namespace> as_namespace() const;
    inline Optional<Template> as_template() const;
    inline Optional<Class> as_class() const;
    inline Optional<DataMember> as_data_member() const;
    Optional<Property> as_property() const;
    Optional<MemberAssertion> as_static_assert() const;
    Optional<BaseUsing> as_base_using() const;
    Optional<DependentFriend> as_dependent_friend() const;
    /* ... the `i`th explicit argument of its template-id */
    TemplateArgument friend_argument(uint32_t i) const;
    inline Optional<Enumeration> as_enumeration() const;
    Optional<Enumerator> as_enumerator() const;
    /* [dcl.typedef]/1: the type a typedef-name names */
    inline Optional<Type> as_type_alias() const;
    /* [temp.param]: the kind of the template-parameter it is */
    inline Optional<TemplateParameterKind> as_template_parameter() const;
    /* [namespace.memdef]/3: declared by a friend alone, so no lookup
       finds it */
    bool is_hidden() const;
    /* [temp.param]: where the template-parameter it is stands */
    Optional<TemplateParameterPosition> template_parameter_position() const;
    /* [temp.param]: the template-parameter it is, of a template
       parameter's declaration */
    TemplateParameter template_parameter() const;
};

} // namespace cplusplus::sema
