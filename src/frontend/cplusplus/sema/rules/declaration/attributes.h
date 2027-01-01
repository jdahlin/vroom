/*
 * attributes.h: [dcl.attr] what an attribute-token means, shared by the
 * rules of declarations and of statements.
 */
#ifndef VCC_CPLUSPLUS_SEMA_RULES_ATTRIBUTES_H
#define VCC_CPLUSPLUS_SEMA_RULES_ATTRIBUTES_H

namespace cplusplus::sema
{

/* [dcl.attr.grammar]/5: what an attribute-specifier-seq appertains to,
   by where it is written; Declared: the entities a declaration declares,
   of kinds its declarators decide */
enum class AttributeSubject : uint8_t {
    Declared,
    Function,
    Variable,
    DataMember,
    Parameter,
    Class,
    Enumeration,
    Enumerator,
    Namespace,
    Type,
    Statement,
    /* [dcl.pre]/3: an attribute-declaration's */
    Nothing,
};

/* what an attribute-token asks of sema */
enum class AttributeMeaning : uint8_t {
    /* [dcl.attr.fallthrough] */
    Fallthrough,
    /* C++23's assume ([ext:clang_later_edition_features]) */
    Assume,
    /* it changes nothing generated or laid out: a diagnostic, a hint to
       an optimizer or a tool ([dcl.attr.grammar]/6 for an
       implementation's) */
    Hint,
    /* [dcl.attr.nodiscard], warn_unused_result; pure and const (UseAdvice) */
    Discard,
    /* [dcl.attr.deprecated] */
    Deprecated,
    /* [dcl.attr.likelihood], of statements (selection-statement.cpp) */
    Likely,
    Unlikely,
    NamesLock,
    MayAlias,
    /* clang's trivial_abi, of a class */
    TrivialAbi,
    /* clang's ptrauth_vtable_pointer, of a class */
    VtableSigning,
    /* clang's coro_return_type, of a class, and coro_wrapper, of a function */
    CoroutineReturnType,
    CoroutineWrapper,
    /* [dcl.attr.nouniqueaddr] */
    NoUniqueAddress,
    /* GNU's packed: a data member or a class's members without padding */
    Packed,
    /* GNU's ms_struct and gcc_struct, of a class */
    BitFieldUnits,
    /* GNU's visibility: of the default visibility, a hint */
    Visibility,
    /* GNU's abi_tag: on a namespace, nothing (its members' names carry
       the namespace already) */
    AbiTag,
    /* clang's using_if_exists, of a using-declarator */
    UsingIfExists,
    /* GNU's attributes that ask something of a symbol (SymbolAttributes),
       and mode, of a type: honoured where the caller takes them
       (AttributeEffects), else refused */
    Weak,
    WeakImport,
    Used,
    Constructor,
    Destructor,
    Section,
    ImportModule,
    ImportName,
    ExportName,
    Alias,
    Ifunc,
    Target,
    GnuInline,
    Nothrow,
    Pure,
    Format,
    Const,
    Overloadable,
    AlwaysInline,
    Naked,
    /* ... with no more to it than its bit (AttributeRule::request) */
    Request,
    TlsModel,
    /* clang's enable_if, of a function */
    EnableIf,
    /* clang's no_specializations, of a template */
    NoSpecializations,
    /* clang's preferred_name, of a class template: the typedef-name that
       __PRETTY_FUNCTION__ writes for its specialization */
    PreferredName,
    /* Windows' dllexport and dllimport */
    Exported,
    Imported,
    Mode,
    /* GNU's vector_size and clang's ext_vector_type, of a type */
    Vector,
    Matrix,
    AddressSpace,
    /* GNU's aligned, of a class, variable or data member */
    Aligned,
    /* clang's internal_linkage */
    InternalLinkage,
    /* GNU's init_priority */
    InitPriority,
    /* clang's annotate: a note in the IR, which vcc does not keep */
    Annotate,
    NoSanitize,
    NoDebug,
    /* clang's pass_object_size and pass_dynamic_object_size */
    PassObjectSize,
    /* clang's diagnose_if */
    DiagnoseIf,
    /* GNU's cleanup, of a local variable */
    Cleanup,
    /* clang's preserve_most and preserve_all, of a function type */
    Convention,
    /* clang's musttail, of a return statement (statements.h) */
    Musttail,
    /* Microsoft's constexpr, of a function or a return statement */
    MsConstexpr,
    /* what it changes sema does not do yet */
    NotAnalysed,
};

/* [ext:gnu_attributes]: what the attributes of a declaration ask of the
   entities it declares, gathered from the places GNU's may be written: the
   decl-specifiers, after the declarator-id, after a function's parameters,
   after the declarator */
struct AttributeEffects {
    /* (copied, so that SymbolAttributes::is_untouched sees the bytes) */
    SymbolAttributes symbol = no_symbol_attributes;
    /* mode(NAME)'s NAME */
    SyntaxElement mode;
    /* ptrauth_vtable_pointer more than once, of a class */
    bool signs_vtable_again = false;
    /* using_if_exists: a using-declarator's (elsewhere it is refused by
       `at`) */
    bool if_exists = false;
    bool of_using_declarator = false;
    /* vector_size, ext_vector_type, neon_vector_type or
       neon_polyvector_type: its argument */
    struct VectorSize {
        /* (of matrix_type(size, columns)) */
        SyntaxElement columns;
        SyntaxElement at, size;
        VectorKind kind = VectorKind::Gnu;
    };
    VectorSize vector;
    /* address_space(N): its N */
    struct AddressSpace {
        SyntaxElement at, number;
    };
    AddressSpace space;
    /* [ext:microsoft_calling_convention] __ptr32 of a ptr-operator, whose
       effects alone are asked for sizes_only */
    bool narrow = false;
    /* a parameter's: the nonnull attribute; its outermost pointer is
       _Nonnull ([ext:clang_nullability]) */
    bool nonnull_pointer = false;
    /* ... on a function: Function::mark_nonnull's */
    uint64_t nonnull = 0;
    uint64_t alignments = 0;
    /* lifetimebound: a parameter's, or in a function's type its implicit
       object parameter's */
    bool lifetimebound = false;
    /* cleanup(f)'s f */
    SyntaxElement cleanup;
    /* msvc::constexpr's name, and the declaration's constexpr or consteval,
       which it cannot be with */
    SyntaxElement microsoft_constexpr;
    SyntaxElement constexpr_specifier;
    /* [ext:clang_c11_noreturn]: _Noreturn among the declaration's
       specifiers */
    SyntaxElement noreturn;
    /* ... and [ext:gnu_attributes] __attribute__((noreturn)) */
    bool vendor_noreturn = false;
    /* a thread-safety attribute's arguments, where it is a variable's */
    SyntaxElement locks;
    bool returns_lock = false;
    /* [ext:microsoft_declspec]: property(get = g, put = p): the accessors'
       identifiers ({}: not given), and __declspec(thread)'s name */
    struct PropertyAccessors {
        SyntaxElement at, get, put;
    };
    PropertyAccessors property;
    SyntaxElement thread;
    /* preserve_most, preserve_all: of the function type declared */
    CallingConvention convention = CallingConvention::Standard;
    /* pass_object_size, pass_dynamic_object_size: its parameter's (0:
       none; see Parameter::object_size) */
    uint8_t object_size = 0;
    /* nothing but that is taken (a ptr-operator's attributes) */
    bool sizes_only = false;
    /* ... and a declaration's, where the declarator has one to take them */
    bool passes_declared = false;
    /* ... and target, a lambda-expression's operator()'s */
    bool of_lambda = false;
    /* each diagnose_if's arguments, in order */
    static constexpr uint32_t most_diagnoses = 16;
    std::array<SyntaxElement, most_diagnoses> diagnoses{};
    uint32_t diagnose_count = 0;
    /* each enable_if's arguments, in order */
    static constexpr uint32_t most_conditions = 4;
    std::array<SyntaxElement, most_conditions> conditions{};
    uint32_t condition_count = 0;
    /* the last attribute written that has an effect, for refusing it on an
       entity that takes none */
    SyntaxElement at;

    /* each preferred_name's argument, in order (more are not looked at:
       it only names a specialization in text) */
    static constexpr uint32_t most_preferred = 8;
    std::array<SyntaxElement, most_preferred> preferred{};
    uint32_t preferred_count = 0;
    void add_preferred(SyntaxElement arguments)
    {
        if (preferred_count < most_preferred)
            preferred[preferred_count++] = arguments;
    }

    /* (one more than there is room for is counted, for refusing it) */
    void add_condition(SyntaxElement arguments)
    {
        if (condition_count < most_conditions)
            conditions[condition_count] = arguments;
        if (condition_count <= most_conditions)
            condition_count++;
    }
    void add_diagnosis(SyntaxElement arguments)
    {
        if (diagnose_count < most_diagnoses)
            diagnoses[diagnose_count] = arguments;
        if (diagnose_count <= most_diagnoses)
            diagnose_count++;
    }
    /* as SymbolAttributes::is_untouched: false says nothing */
    inline bool is_untouched() const;
    void merge(const AttributeEffects &other)
    {
        if (other.is_untouched())
            return;
        symbol.merge(other.symbol);
        if (other.object_size)
            object_size = other.object_size;
        nonnull |= other.nonnull;
        vendor_noreturn = vendor_noreturn || other.vendor_noreturn;
        alignments |= other.alignments;
        for (uint32_t i = 0; i < other.diagnose_count; i++)
            add_diagnosis(other.diagnoses[std::min(i, most_diagnoses - 1)]);
        if_exists = if_exists || other.if_exists;
        if (other.mode)
            mode = other.mode;
        if (other.vector.at)
            vector = other.vector;
        if (other.space.at)
            space = other.space;
        if (other.cleanup)
            cleanup = other.cleanup;
        if (other.microsoft_constexpr)
            microsoft_constexpr = other.microsoft_constexpr;
        if (other.locks)
            locks = other.locks;
        returns_lock = returns_lock || other.returns_lock;
        if (other.property.at)
            property = other.property;
        if (other.thread)
            thread = other.thread;
        if (other.convention != CallingConvention::Standard)
            convention = other.convention;
        for (uint32_t i = 0; i < other.condition_count; i++)
            add_condition(other.conditions[std::min(i, most_conditions - 1)]);
        for (uint32_t i = 0; i < other.preferred_count; i++)
            add_preferred(other.preferred[i]);
        if (other.at)
            at = other.at;
    }
    /* an attribute honoured: no longer an effect to refuse */
    VectorSize take_vector()
    {
        return take(vector, vector.at);
    }
    AddressSpace take_space()
    {
        return take(space, space.at);
    }
    PropertyAccessors take_property()
    {
        return take(property, property.at);
    }
    SyntaxElement take_thread()
    {
        return take(thread, thread);
    }
    SyntaxElement take_cleanup()
    {
        return take(cleanup, cleanup);
    }
    CallingConvention take_convention()
    {
        return take(convention, convention != CallingConvention::Standard);
    }
    /* after one was taken: nothing to refuse when it was the last */
    void settle()
    {
        if (asks_nothing_else())
            at = {};
    }
    bool asks_nothing_else() const
    {
        return symbol.asks_nothing() && !mode && !vector.at && !space.at &&
               !cleanup && !property.at && !thread &&
               convention == CallingConvention::Standard;
    }

  private:
    template <class Attribute, class Asked>
    Attribute take(Attribute &one, Asked asked)
    {
        Attribute taken = std::exchange(one, {});
        if (asked)
            settle();
        return taken;
    }
};

inline constexpr AttributeEffects no_attribute_effects{};

inline bool AttributeEffects::is_untouched() const
{
    static_assert(std::is_trivially_copyable_v<AttributeEffects>);
    return __builtin_memcmp(this, &no_attribute_effects, sizeof *this) == 0;
}

/* what the attributes gathered in `effects` ask of an entity that takes
   none of it, refused */
[[nodiscard]] Checked no_effects(Context &context,
                                 const AttributeEffects &effects);

/* [ext:gnu_asm_labels], [ext:gnu_attributes]: the asm label and the
   attributes `written` after a declarator ({}: none), added to `effects` */
[[nodiscard]] Checked gnu_declarator(Context &context, SyntaxElement written,
                                     AttributeEffects &effects);

struct AttributeRule {
    std::string_view identifier;
    AttributeMeaning meaning = AttributeMeaning::NotAnalysed;
    /* the namespaces it is in: bits of SourceReader::AttributeNamespace */
    uint8_t scopes = 0;
    /* what it may appertain to: bits of AttributeSubject (all: no rule) */
    uint16_t subjects = 0;
    /* clang's words for those, in "only applies to ..." */
    const char *applies_to = "";
    /* [impl.clang] on another entity: ignored with a warning
       (-Wignored-attributes), not an error */
    bool elsewhere_ignored = false;
    const char *subclause = "";
    /* a Request's */
    SymbolRequest request = {};
};

/* the rule of an attribute ({}: one sema has no row for) */
Optional<const AttributeRule &>
attribute_rule(Context &context, const syntax::SyntaxAttribute &a);

/* [ext:gnu_attributes]: an argument of an annotate attribute of a template,
   at `at` in the attribute `written`, with an instantiation's arguments */
Checked instantiated_annotation(Context &context, SyntaxElement written,
                                Expression argument, Location at);

/* [impl.clang]: the expressions a thread-safety attribute names its locks by,
   unevaluated; `arguments` is what the attribute has in parentheses */
Checked lock_names(Context &context, SyntaxElement arguments);

/* [dcl.attr.grammar]/5: each attribute of `seq` appertains to `subject`:
   what it may appertain to checked (its arguments the parser's), what it
   asks for added to `effects`; one sema cannot honour, or that has an
   effect no one takes, refused */
[[nodiscard]] Checked
attributes(Context &context, SyntaxElement seq, AttributeSubject subject,
           Optional<AttributeEffects &> effects = none_value);

/* [dcl.align]/2, [ext:gnu_attributes]: the alignment in bytes `asked` for
   at `at` (0: alignas(0), "has no effect") */
Analysed<uint32_t> alignment_value(Context &context, Location at,
                                   Expression asked, bool alignas_);
/* [dcl.align]/4: `asked` with one more value-dependent alignment, of which
   an instantiation takes the strictest */
void add_dependent_alignment(Context &context, SymbolAttributes &asked,
                             Expression value);
/* [dcl.align]/5: "The combined effect of all alignment-specifiers in a
   declaration shall not specify an alignment that is less strict than the
   alignment that would be required for the entity being declared if all
   alignment-specifiers appertaining to that entity were omitted" */
[[nodiscard]] Checked strict_enough(Context &context, Location at,
                                    const SymbolAttributes &asked, Type type);

/* [ext:gnu_attributes]: `type` with the machine mode `mode` names */
Analysed<Type> type_of_mode(Context &context, SyntaxElement mode, Type type);

/* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: a vector of `type`
   (vector-type.cpp); `type` itself without such an attribute */
/* [ext:clang_matrix_type]: matrix_type on a declaration of no typedef */
Failed matrix_of_no_typedef(Context &context, SyntaxElement attribute);
Analysed<Type> vector_type(Context &context, AttributeEffects::VectorSize asked,
                           Type type);
/* [impl.clang]: an integer or floating-point type; of vector_size not
   bool, of ext_vector_type an unscoped enumeration too */
bool is_lane_type(Type type, bool extended);
/* ... how many lanes the constant `written` asks for: bytes, or lanes of
   an extended one */
Analysed<uint32_t> vector_lanes(Context &context, Location at, Type element,
                                Expression written, bool extended);
/* `seq` has an attribute that makes another type: vector_size,
   ext_vector_type or address_space */
bool makes_type(Context &context, SyntaxElement seq);
/* ... those of `seq`, a declaration's own, to `effects`: they are of the
   type its specifiers name, as entity_attributes knows; and to `thread`,
   [ext:microsoft_declspec]: the `thread` of a __declspec in `seq` ({}: none),
   a specifier of the declaration it is written before (one walk of `seq`
   for both) */
[[nodiscard]] Checked
type_making_attributes(Context &context, SyntaxElement seq,
                       AttributeEffects &effects,
                       Optional<SyntaxElement &> thread = none_value);

/* [ext:clang_address_space]: `type` in the address space `asked` names;
   `type` itself without such an attribute */
Analysed<Type> in_address_space(Context &context,
                                AttributeEffects::AddressSpace asked,
                                Type type);

/* [abi:mangle.abi-tag], [impl.clang]: a redeclaration of `declared` at
   `at` asking `asked` adds no abi_tag its first declaration lacks */
[[nodiscard]] Checked same_abi_tag(Context &context, Declaration declared,
                                   const SymbolAttributes &asked, Location at);

/* [ext:microsoft_declspec], [impl.msvc]: ... that asks no dllimport where
   an earlier one did: the unit's own from here on, with a warning */
Checked same_import(Context &context, Declaration declared,
                    const SymbolAttributes &asked, Location at);

/* [ext:microsoft_declspec]: ... has no other uuid than an earlier one */
[[nodiscard]] Checked same_guid(Context &context, Declaration declared,
                                const SymbolAttributes &asked, Location at);

/* [ext:gnu_asm_labels], [impl.clang]: ... has no other asm label than an
   earlier one */
[[nodiscard]] Checked same_asm_label(Context &context, Declaration declared,
                                     const SymbolAttributes &asked,
                                     Location at);

/* what a function's declaration asks of `seq`, in one walk of it:
   [dcl.attr.noreturn]: whether the standard noreturn attribute is in it,
   and GNU's, which any declaration may have ([ext:gnu_attributes]);
   [ext:gnu_attributes]: whether it has __attribute__((nonnull)) */
struct FunctionAttributes {
    bool noreturn = false, vendor_noreturn = false;
    /* ([ext:gnu_attributes]: Function::mark_nonnull's) */
    uint64_t nonnull = 0;
    uint64_t alignments = 0;
};
FunctionAttributes function_attributes(Context &context, SyntaxElement seq);

/* the arguments of a ptrauth_vtable_pointer attribute */
Checked vtable_signing(Context &context, const syntax::SyntaxAttribute &a);
/* ... and the class `of`, complete, it is an attribute of */
Checked vtable_signed(Context &context, Location at, Class of);

} // namespace cplusplus::sema

#endif
