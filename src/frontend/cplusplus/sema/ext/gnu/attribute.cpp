/*
 * attribute.cpp: [ext:gnu_attributes] GCC's attribute syntax (GCC manual
 * 6.39, Attribute Syntax), which clang accepts as GCC does:
 *
 *     gnu-attribute-specifier:
 *         __attribute__ ( ( gnu-attribute-list ) )
 *
 *     gnu-attribute-specifier-seq:
 *         gnu-attribute-specifier-seq_opt gnu-attribute-specifier
 *
 *     gnu-attribute-list:
 *         gnu-attribute_opt
 *         gnu-attribute-list , gnu-attribute_opt
 *
 *     gnu-attribute:
 *         identifier
 *         identifier ( gnu-attribute-arguments_opt )
 *
 *     gnu-attribute-arguments:
 *         identifier
 *         identifier , expression-list
 *         expression-list
 *
 * An attribute's identifier may be a keyword, as an attribute-token's
 * ([dcl.attr.grammar]/5).  Where it goes:
 *
 *     attribute-specifier:
 *         gnu-attribute-specifier
 *
 *     decl-specifier:
 *         gnu-attribute-specifier
 *
 *     declarator:
 *         ptr-declarator gnu-attribute-specifier-seq
 *         noptr-declarator parameters-and-qualifiers trailing-return-type gnu-attribute-specifier-seq
 *
 *     named-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt identifier gnu-attribute-specifier-seq { namespace-body }
 *
 *     unnamed-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt gnu-attribute-specifier-seq { namespace-body }
 *
 * "An attribute specifier list may appear as part of a struct, union or
 * enum specifier", "immediately before a declarator", "immediately before
 * the comma, = or semicolon terminating the declaration of an identifier
 * other than a function definition", and among the declaration specifiers.
 * The places the standard has for an attribute-specifier-seq take this
 * one too (at_attribute_specifier); the others are entered from their
 * production: gnu_attributes_after_declarator, decl_specifier_seq,
 * namespace_definition.
 *
 * ("The parameters ... can be: an identifier ... ; an identifier followed
 * by a comma and a non-empty comma-separated list of expressions ... ; a
 * possibly empty comma-separated list of expressions.")  What an attribute
 * means, and which of them it takes, is not grammar.
 */
#include "common/int128.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <bit>
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/* GCC manual 6.33 Declaring Attributes of Functions, 6.34 Specifying
   Attributes of Variables: the attributes analysis has rules for, by
   spelling (each also as __name__) */
struct GnuAttributeRule {
    const char *name = "";
    GnuFlags flag;
    /* what it may appertain to (any: not checked yet) */
    AttributeSubjects subjects = AttributeSubjects::all();
};

static const auto gnu_attribute_rules = std::to_array<const GnuAttributeRule>({
    /* "noinline: This function attribute prevents a function from being
       considered for inlining."  noipa: "Disable interprocedural
       optimizations between the function with this attribute and its
       callers, as if the body of the function is not available when
       optimizing callers and the callers are unavailable when optimizing
       the body" (no inlining, which is the one vcc does) */
    {.name = "noinline", .flag = GnuFlag::Noinline},
    {.name = "noipa", .flag = GnuFlag::Noinline},
    /* [ext:gnu_attributes] "preserve_most: On X86-64 and AArch64
       targets, this attribute changes the calling convention of a function"
       (the callee keeps more registers; preserve_all the vector ones too) */
    {.name = "preserve_most", .flag = GnuFlag::PreserveMost},
    {.name = "preserve_all", .flag = GnuFlag::PreserveAll},
    /* "always_inline: Generally, functions are not inlined unless
       optimization is specified.  For functions declared inline, this
       attribute inlines the function independent of any restrictions" */
    {.name = "always_inline", .flag = GnuFlag::AlwaysInline},
    /* "gnu_inline: ... the definition is used only for inlining" (in C++
       whether or not it is declared extern; sema.h) */
    {.name = "gnu_inline", .flag = GnuFlag::InlineDefinition},
    /* "noreturn: ... cannot return" */
    {.name = "noreturn", .flag = GnuFlag::Noreturn},
    /* "weak: The weak attribute causes a declaration of an external symbol
       to be emitted as a weak symbol rather than a global." */
    {.name = "weak", .flag = GnuFlag::Weak},
    {.name = "weak_import", .flag = GnuFlag::WeakImport},
    /* "weakref ("target"): The weakref attribute marks a declaration as a
       weak reference.  Without arguments, it should be accompanied by an
       alias attribute naming the target symbol."  "alias ("target"): The
       alias attribute causes the declaration to be emitted as an alias for
       another symbol" (arguments taken below) */
    {.name = "weakref",
     .flag = GnuFlag::WeakRef,
     .subjects = AttributeSubject::Function | AttributeSubject::Variable},
    {.name = "alias",
     .flag = GnuFlag::Alias,
     .subjects = AttributeSubject::Function | AttributeSubject::Variable},
    /* clang: "internal_linkage changes the linkage type of the declaration
       to internal.  This is similar to C-style static, but can be used on
       classes and class methods" */
    {.name = "internal_linkage",
     .flag = GnuFlag::InternalLinkage,
     .subjects = AttributeSubject::Function | AttributeSubject::Variable |
                 AttributeSubject::Class},
    /* "used: This attribute, attached to a function, means that code must
       be emitted for the function even if it appears that the function is
       not referenced." */
    {.name = "used", .flag = GnuFlag::Used},
    /* "retain: This attribute, attached to a function or variable, prevents
       the linker from garbage-collecting its section." */
    {.name = "retain", .flag = {}},
    /* "optnone: Clang's attribute disabling optimization for a function." */
    {.name = "optnone", .flag = {}},
    /* "section ("section-name"): Normally, the compiler places the code it
       generates in the text section.  Sometimes, however, you need
       additional sections" (its argument is taken below) */
    {.name = "section",
     .flag = GnuFlag::Section,
     .subjects = AttributeSubject::Function | AttributeSubject::Variable},
    /* "packed: The packed attribute specifies that a structure member
       should have the smallest possible alignment—one bit for a bit-field
       and one byte otherwise, unless a larger value is specified with the
       aligned attribute." (ignored elsewhere, clang's warning) */
    {.name = "packed",
     .flag = GnuFlag::Packed,
     .subjects = AttributeSubject::Class | AttributeSubject::Enumeration |
                 AttributeSubject::DataMember},
    /* clang: "enum_extensibility: ... whether an enum is open or closed",
       flag_enum: "the enumerators are flags": read for diagnostics only */
    {.name = "enum_extensibility",
     .flag = {},
     .subjects = AttributeSubject::Enumeration},
    {.name = "flag_enum",
     .flag = {},
     .subjects = AttributeSubject::Enumeration},
    /* "visibility (visibility_type)": "default" only, the visibility
       vcc's symbols have; clang's type_visibility the same for a type's
       vague linkage (libc++'s namespace std) */
    {.name = "visibility", .flag = GnuFlag::DefaultVisibility},
    {.name = "type_visibility", .flag = GnuFlag::DefaultVisibility},
    /* clang: "abi_tag ("tag", ...): The abi_tag attribute can be applied to
       a function, variable, class or inline namespace declaration to
       modify the mangled name of the entity" (one tag, on a function or
       variable, here) */
    {.name = "abi_tag", .flag = GnuFlag::AbiTag},
    /* clang: "exclude_from_explicit_instantiation: ... a member of a class
       template is not part of an explicit instantiation of that class
       template" */
    {.name = "exclude_from_explicit_instantiation",
     .flag = GnuFlag::ExcludeFromExplicitInstantiation},
    /* clang's using_if_exists: a using-declarator whose name is not
       found declares nothing */
    {.name = "using_if_exists", .flag = GnuFlag::UsingIfExists},
    /* "constructor", "constructor (priority)", "destructor",
       "destructor (priority)": "The constructor attribute causes the
       function to be called automatically before execution enters main ().
       Similarly, the destructor attribute causes the function to be called
       automatically after main () completes or exit () is called."  "You
       may provide an optional integer priority to control the order in
       which constructor and destructor functions are run.  A constructor
       with a smaller priority number runs before a constructor with a
       larger priority number; the opposite relationship holds for
       destructors." (below) */
    {.name = "constructor", .flag = GnuFlag::Constructor},
    {.name = "destructor", .flag = GnuFlag::Destructor},
    /* "cleanup (cleanup_function)": "The cleanup attribute runs a function
       when the variable goes out of scope.  This attribute can only be
       applied to auto function scope variables ... The function must take
       one parameter, a pointer to a type compatible with the variable."
       (below) */
    {.name = "cleanup", .flag = GnuFlag::Cleanup},
    /* "init_priority (priority)": the order of the dynamic initialization of
       namespace-scope objects (the priority is gnu_priority) */
    {.name = "init_priority", .flag = {}},
    /* "aligned (alignment)" (below) */
    {.name = "aligned", .flag = GnuFlag::Aligned},
    /* "mode (mode)": the size of the type of a typedef or variable by the
       name of a machine mode (below) */
    {.name = "mode", .flag = GnuFlag::Mode},
    /* "vector_size (bytes)": the type of a typedef or variable is a vector
       of its type's elements (gnu_vector_type) */
    {.name = "vector_size", .flag = GnuFlag::VectorSize},
    /* the attributes that change no code vcc generates: they say what a
       function or variable does (const, pure, nothrow, leaf, malloc,
       returns_nonnull, nonnull, format, format_arg, alloc_size,
       alloc_align), ask for a diagnostic (unused, maybe_unused,
       warn_unused_result, deprecated, sentinel), or name an optimization
       vcc does not do (noclone, cold, hot, flatten, no_icf, no_reorder,
       artificial), or ask for an instrumentation vcc does not
       add (no_sanitize("cfi"): libc++'s _LIBCPP_NO_CFI) */
    /* "may_alias: Accesses through pointers to types with this attribute
       are not subject to type-based alias analysis, but are instead
       assumed to be able to alias any other type of objects" (vcc does no
       type-based alias analysis); "nonstring: ... an object or member
       declaration with type array of char, signed char, or unsigned char,
       or pointer to such a type is intended to store character arrays that
       do not necessarily contain a terminating NUL" (a diagnostic's
       hint) */
    /* clang's nodebug (GnuFlag::Nodebug: an inlined copy keeps its
       caller's line rows), min_vector_width(N) (the widest vector the
       function uses: an optimization hint) and GCC's target("features")
       (<immintrin.h>'s intrinsics: the features the function's
       instructions need, which -m options of the compilation give) */
    /* [ext:microsoft_declspec] __declspec's dllexport: on clang's target
       (-triple aarch64-unknown-linux-gnu) "__declspec attribute
       'dllexport' is not supported" (-Wignored-attributes), accepted with
       no effect (dllimport has one: a variable it declares without an
       initializer is not a definition, gnu_dllimport); novtable (no vtable stores in an abstract
       class's constructors), restrict and noalias (results or accesses
       that do not alias) and allocator change no code vcc generates */
    {.name = "dllexport", .flag = {}},
    {.name = "dllimport", .flag = GnuFlag::Dllimport},
    /* selectany: a COMDAT definition of a variable, which clang's target
       ignores like dllexport */
    {.name = "selectany", .flag = {}},
    {.name = "novtable", .flag = {}},
    {.name = "restrict", .flag = {}},
    {.name = "noalias", .flag = {}},
    {.name = "allocator", .flag = {}},
    {.name = "nodebug", .flag = GnuFlag::Nodebug},
    /* [ext.clang] "preferred_type (type): the type a bit-field's value is
       shown as by a debugger" (LLVM's bit-fields of enum or bool): debug
       information only, nothing for analysis */
    {.name = "preferred_type", .flag = {}},
    /* [ext.clang] "uninitialized": a local variable left out of
       -ftrivial-auto-var-init */
    {.name = "uninitialized", .flag = GnuFlag::Uninitialized},
    /* [ext.clang] "no_destroy": no registration of the static or thread
       variable's destructor at exit */
    {.name = "no_destroy", .flag = GnuFlag::NoDestroy},
    {.name = "min_vector_width", .flag = {}},
    {.name = "target", .flag = {}},
    /* [ext.clang] target_version("FEATURES"): function multiversioning,
       one definition per version (function_version, declare()) */
    {.name = "target_version", .flag = {}},
    {.name = "may_alias", .flag = {}},
    {.name = "nonstring", .flag = {}},
    {.name = "unused", .flag = {}},
    {.name = "maybe_unused", .flag = {}},
    {.name = "noclone", .flag = {}},
    {.name = "const", .flag = {}},
    {.name = "pure", .flag = {}},
    {.name = "nothrow", .flag = GnuFlag::Nothrow},
    {.name = "leaf", .flag = {}},
    {.name = "cold", .flag = {}},
    {.name = "hot", .flag = {}},
    {.name = "malloc", .flag = {}},
    {.name = "returns_nonnull", .flag = {}},
    {.name = "nonnull", .flag = GnuFlag::Nonnull},
    {.name = "format", .flag = {}},
    {.name = "format_arg", .flag = {}},
    {.name = "alloc_size", .flag = {}},
    {.name = "alloc_align", .flag = {}},
    /* assume_aligned(alignment), a hint about a returned pointer vcc does
       not use (below); tls_model("..."), a choice among access sequences
       for a thread-local variable, of which vcc keeps its own (V8's
       cppgc allocation functions and g_current_isolate_) */
    {.name = "assume_aligned", .flag = {}},
    {.name = "tls_model", .flag = {}},
    {.name = "warn_unused_result", .flag = {}},
    {.name = "deprecated", .flag = {}},
    /* clang's unavailable("message"): a use is an error (unavailable_use) */
    {.name = "unavailable", .flag = GnuFlag::Unavailable},
    {.name = "sentinel", .flag = {}},
    {.name = "flatten", .flag = {}},
    /* clang's not_tail_called: calls of the function are not made as tail
       calls, which a backtrace sees and the program does not
       (partition_alloc's crash reporting functions) */
    {.name = "not_tail_called", .flag = {}},
    {.name = "no_icf", .flag = {}},
    {.name = "no_reorder", .flag = {}},
    {.name = "artificial", .flag = {}},
    {.name = "no_instrument_function", .flag = GnuFlag::NoInstrument},
    {.name = "no_stack_protector", .flag = GnuFlag::NoStackProtector},
    {.name = "no_profile_instrument_function", .flag = {}},
    {.name = "no_sanitize", .flag = {}},
    {.name = "no_sanitize_address", .flag = {}},
    {.name = "no_sanitize_memory", .flag = {}},
    {.name = "no_sanitize_thread", .flag = {}},
    /* (only a stack trace could tell a tail call from a call) */
    {.name = "disable_tail_calls", .flag = {}},
    {.name = "analyzer_noreturn", .flag = {}},
    /* clang's noescape: a pointer parameter does not escape the call
       (libc++'s _LIBCPP_NOESCAPE), a promise vcc does not use */
    {.name = "noescape", .flag = {}},
    /* clang's availability(PLATFORM, introduced = V, ...): a diagnostic
       when the deployment target is older (libc++'s
       _LIBCPP_INTRODUCED_IN_LLVM_N_ATTRIBUTE) */
    {.name = "availability", .flag = {}},
    /* clang's swift_attr("..."): an annotation for Swift's importer (the
       SDK's __swift_nonisolated_unsafe) */
    {.name = "swift_attr", .flag = {}},
    /* clang's overloadable, pass_object_size and pass_dynamic_object_size
       (glibc _FORTIFY_SOURCE=2): overloadable allows C overloading (no-op in
       C++); pass_[dynamic_]object_size passes hidden object-size info for
       __builtin_object_size (no-op without fortify lowering) */
    {.name = "overloadable", .flag = GnuFlag::Overloadable},
    {.name = "pass_object_size", .flag = GnuFlag::PassObjectSize},
    {.name = "pass_dynamic_object_size", .flag = GnuFlag::PassObjectSize},
    /* clang's diagnose_if(condition, message, "warning" | "error"): a
       diagnostic at a call where the condition holds (libc++'s
       _LIBCPP_DIAGNOSE_WARNING and _LIBCPP_CHECK_*_MEMORY_ORDER), analysed
       and evaluated at the calls (diagnose-if.cpp) */
    {.name = "diagnose_if", .flag = GnuFlag::DiagnoseIf},
    /* clang's thread-safety attributes (libc++'s _LIBCPP_CAPABILITY,
       _LIBCPP_ACQUIRE_CAPABILITY, ...): arguments are expressions naming
       members or this, or a string; checked only under -Wthread-safety,
       which vcc does not do */
    /* clang's consumed-analysis attributes (-Wconsumed): typestates a
       warning pass tracks; vcc has no such pass */
    {.name = "consumable", .flag = {}},
    {.name = "callable_when", .flag = {}},
    {.name = "set_typestate", .flag = {}},
    {.name = "test_typestate", .flag = {}},
    {.name = "param_typestate", .flag = {}},
    {.name = "return_typestate", .flag = {}},
    {.name = "consumable_auto_cast_state", .flag = {}},
    {.name = "consumable_set_state_on_read", .flag = {}},
    {.name = "fastcall", .flag = {}},
    {.name = "stdcall", .flag = {}},
    {.name = "thiscall", .flag = {}},
    {.name = "cdecl", .flag = {}},
    {.name = "pascal", .flag = {}},
    {.name = "regparm", .flag = {}},
    {.name = "capability", .flag = {}},
    {.name = "lockable", .flag = {}},
    {.name = "scoped_lockable", .flag = {}},
    {.name = "acquire_capability", .flag = {}},
    {.name = "acquire_shared_capability", .flag = {}},
    {.name = "release_capability", .flag = {}},
    {.name = "release_shared_capability", .flag = {}},
    {.name = "release_generic_capability", .flag = {}},
    {.name = "try_acquire_capability", .flag = {}},
    {.name = "try_acquire_shared_capability", .flag = {}},
    {.name = "requires_capability", .flag = {}},
    {.name = "requires_shared_capability", .flag = {}},
    {.name = "no_thread_safety_analysis", .flag = {}},
    {.name = "guarded_by", .flag = {}},
    {.name = "pt_guarded_by", .flag = {}},
    {.name = "guarded_var", .flag = {}},
    {.name = "pt_guarded_var", .flag = {}},
    {.name = "acquired_before", .flag = {}},
    {.name = "acquired_after", .flag = {}},
    {.name = "locks_excluded", .flag = {}},
    {.name = "assert_capability", .flag = {}},
    {.name = "assert_shared_capability", .flag = {}},
    {.name = "exclusive_lock_function", .flag = {}},
    {.name = "shared_lock_function", .flag = {}},
    {.name = "unlock_function", .flag = {}},
    {.name = "exclusive_trylock_function", .flag = {}},
    {.name = "shared_trylock_function", .flag = {}},
    {.name = "exclusive_locks_required", .flag = {}},
    {.name = "shared_locks_required", .flag = {}},
    {.name = "lock_returned", .flag = {}},
    {.name = "assert_exclusive_lock", .flag = {}},
    {.name = "assert_shared_lock", .flag = {}},
    /* [ext:gnu_attributes] x86's interrupt and no_caller_saved_registers:
       on clang's target (-triple aarch64-unknown-linux-gnu) "unknown
       attribute 'interrupt' ignored" (-Wunknown-attributes), accepted with
       no effect */
    {.name = "interrupt", .flag = {}},
    /* [ext:gnu_attributes] transparent_union: in C++ clang's
       "'transparent_union' attribute ignored" (-Wignored-attributes) */
    {.name = "transparent_union", .flag = {}},
    {.name = "no_caller_saved_registers", .flag = {}},
    /* GCC's warning("text") and error("text") on a function: a diagnostic
       at a call, which this front end does not raise (MinGW-w64's gets) */
    {.name = "warning", .flag = {}},
    /* returns_twice (setjmp): no code vcc generates depends on it */
    {.name = "returns_twice", .flag = {}},
    {.name = "error", .flag = {}},
    /* [ext:gnu_attributes] attributes clang accepts and that change no code
       vcc generates: optnone (no optimization), the consumed analysis
       (consumable, callable_when, param_typestate, test_typestate),
       reentrant_capability (thread-safety analysis) and preferred_type (a
       debugger's hint for a bit-field).  Not yet: set_typestate and
       return_typestate (an argument count and kind to check),
       pass_object_size */
    {.name = "optnone", .flag = {}},
    /* clang's minsize: optimize the function for size (LLVM's
       LLVM_ATTRIBUTE_MINSIZE), a hint with no effect on meaning */
    {.name = "minsize", .flag = {}},
    {.name = "consumable", .flag = {}},
    {.name = "callable_when", .flag = {}},
    {.name = "param_typestate", .flag = {}},
    {.name = "test_typestate", .flag = {}},
    {.name = "reentrant_capability", .flag = {}},
    /* clang's hints and diagnostics-only attributes: accepted with no
       effect on what vcc analyses or generates (subject and arguments
       unchecked).  Those that change a type, linkage, layout or the
       calling convention (address_space, matrix_type, uuid, trivial_abi,
       stdcall, ...) stay refused: ignoring them would give wrong code */
    {.name = "consumable_auto_cast_state", .flag = {}},
    {.name = "set_typestate", .flag = {}},
    {.name = "callback", .flag = {}},
    {.name = "speculative_load_hardening", .flag = {}},
    {.name = "no_speculative_load_hardening", .flag = {}},
    {.name = "no_split_stack", .flag = {}},
    {.name = "cfi_canonical_jump_table", .flag = {}},
    {.name = "malloc_span", .flag = {}},
    {.name = "noderef", .flag = {}},
    {.name = "reinitializes", .flag = {}},
    {.name = "modular_format", .flag = {}},
    {.name = "cf_returns_retained", .flag = {}},
    {.name = "cf_consumed", .flag = {}},
    /* clang's require_constant_initialization: "This attribute specifies
       that the variable to which it is attached is intended to have a
       constant initializer" (constinit's rule, as the declarator's) */
    {.name = "require_constant_initialization",
     .flag = GnuFlag::RequireConstantInitialization},
    /* clang's enable_if(condition, message) (below) */
    {.name = "enable_if", .flag = GnuFlag::EnableIf},
});

/* the rule of an attribute's spelling, none if analysis has none */
static Optional<const GnuAttributeRule &>
gnu_attribute_rule_of(const char *name, size_t length)
{
    /* "You may optionally specify attribute names with __ preceding and
       following the name." */
    if (length > 4 && name[0] == '_' && name[1] == '_' &&
        name[length - 1] == '_' && name[length - 2] == '_') {
        name += 2;
        length -= 4;
    }
    /* (the first character before the length: most names differ there) */
    for (const GnuAttributeRule &r : gnu_attribute_rules)
        if (length && r.name[0] == name[0] && strlen(r.name) == length &&
            !memcmp(r.name, name, length))
            return r;
    return none_value;
}

/* what the parser asks of the table: whether analysis has a rule for the
   attribute's spelling (without the __ around it) ... */
VPRIV bool gnu_attribute_has_rule(const char *name, size_t length)
{
    return static_cast<bool>(gnu_attribute_rule_of(name, length));
}

/* ... and whether that rule has an effect the standard syntax's rules do
   not give already */
VPRIV bool gnu_attribute_rule_has_effect(const char *name, size_t length)
{
    Optional<const GnuAttributeRule &> rule =
        gnu_attribute_rule_of(name, length);
    return rule && strcmp(rule->name, "noreturn") &&
           !gnu_attribute_without_effect(rule->name);
}

VPRIV bool has_gnu_attribute(const SyntaxTree &tree, NodeIndex n)
{
    if (tree[n].kind == SyntaxKind::GnuAttributeSpecifier)
        return true;
    if (tree[n].kind != SyntaxKind::AttributeSpecifierSeq)
        return false;
    for (uint32_t i = 0; i < tree[n].child_count; i++) {
        SyntaxChild c = tree.children(n)[i];
        if (!c.is_token() &&
            tree[c.node()].kind == SyntaxKind::GnuAttributeSpecifier)
            return true;
    }
    return false;
}

VPRIV bool only_gnu_attributes(const SyntaxTree &tree, NodeIndex n)
{
    if (tree[n].kind == SyntaxKind::GnuAttributeSpecifier)
        return true;
    if (tree[n].kind != SyntaxKind::AttributeSpecifierSeq)
        return false;
    for (uint32_t i = 0; i < tree[n].child_count; i++) {
        SyntaxChild c = tree.children(n)[i];
        if (c.is_token() ||
            tree[c.node()].kind != SyntaxKind::GnuAttributeSpecifier)
            return false;
    }
    return true;
}

/* [ext:microsoft_declspec] the attributes only __declspec has: on clang's
   target (-triple aarch64-unknown-linux-gnu) align(N) is aligned's, and
   empty_bases and layout_version are accepted with no effect on what vcc
   generates (selectany and code_seg have rules of their own to check) */
static const auto microsoft_declspec_rules =
    std::to_array<const GnuAttributeRule>({
        {.name = "align", .flag = GnuFlag::Aligned},
        {.name = "empty_bases", .flag = {}},
        {.name = "layout_version", .flag = {}},
        /* the CRT's: a COMDAT any variable is a weak one; the others
           describe a function or class to the optimizer or a tool */
        {.name = "selectany", .flag = GnuFlag::Selectany},
        {.name = "allocator", .flag = {}},
        {.name = "jitintrinsic", .flag = {}},
        {.name = "novtable", .flag = {}},
        {.name = "noalias", .flag = {}},
        {.name = "restrict", .flag = {}},
        {.name = "nothrow", .flag = {}},
        {.name = "safebuffers", .flag = {}},
        {.name = "no_sanitize_address", .flag = {}},
        {.name = "code_seg", .flag = {}},
        {.name = "no_init_all", .flag = {}},
        {.name = "property", .flag = GnuFlag::MsProperty},
        {.name = "thread", .flag = GnuFlag::MsThread},
    });

VPRIV AttributeRule gnu_attribute_rule_named(const char *name, size_t length)
{
    AttributeRule r;
    if (Optional<const GnuAttributeRule &> rule =
            gnu_attribute_rule_of(name, length)) {
        r.known = true;
        r.subjects = rule->subjects;
        r.flag = rule->flag;
    }
    return r;
}

/* [ext:clang_ext_vector_type] ext_vector_type or __ext_vector_type__ */
static bool spelling_is_ext_vector_type(const OwnedBuffer &spelling)
{
    const char *name = spelling.data();
    size_t length = spelling.size();
    if (length > 4 && name[0] == '_' && name[1] == '_') {
        name += 2;
        length -= 4;
    }
    return length == 15 && !memcmp(name, "ext_vector_type", 15);
}

/* [ext:clang_matrix_type] matrix_type or __matrix_type__ */
static bool spelling_is_matrix_type(const OwnedBuffer &spelling)
{
    const char *name = spelling.data();
    size_t length = spelling.size();
    if (length > 4 && name[0] == '_' && name[1] == '_') {
        name += 2;
        length -= 4;
    }
    return length == 11 && !memcmp(name, "matrix_type", 11);
}

/* [dcl.spec]/1: an attribute-specifier among the decl-specifiers appertains
   to the type the specifiers before it determine; clang's
   [[clang::ext_vector_type(N)]] (libc++'s libc, a partial specialization on
   T [[clang::ext_vector_type(N)]]) is the standard spelling of
   __attribute__((ext_vector_type(N))).  is: c is exactly that attribute,
   whose count is then in g. */
AnalysisResult SemanticAnalysis::clang_ext_vector_attribute(SyntaxElement c,
                                                            GnuAttributeSet &g,
                                                            bool &is)
{
    is = false;
    DeclarationTail specifier(c, 2);
    DeclarationTail attribute(SyntaxRef(specifier.first), 0);
    DeclarationTail scoped_token(SyntaxRef(attribute.first), 0);
    if (!c.is(SyntaxKind::AttributeSpecifier) || c.size() != 5 ||
        !specifier.first.is(SyntaxKind::Attribute) || attribute.count != 2 ||
        !attribute.first.is(SyntaxKind::AttributeScopedToken) ||
        scoped_token.count != 3 || !scoped_token.first.is_token() ||
        !scoped_token.third.is_token() ||
        !attribute.second.is(SyntaxKind::AttributeArgumentClause) ||
        attribute.second.size() != 3)
        return AnalysisResult::WellFormed;
    OwnedBuffer ns, name;
    tokens.spelling(scoped_token.first.token(), ns.get());
    tokens.spelling(scoped_token.third.token(), name.get());
    if (ns.size() != 5 || memcmp(ns.data(), "clang", 5) ||
        !spelling_is_ext_vector_type(name) ||
        !tokens.files.behavior.has(Extension::ClangExtVectorType))
        return AnalysisResult::WellFormed;
    is = true;
    return clang_ext_vector_count(
        c, first_element(attribute.second.elements(1)), g);
}

/* abi_tag's argument: one ordinary string-literal of identifier
   characters, the same as an earlier one */
AnalysisResult SemanticAnalysis::add_gnu_abi_tag(SyntaxRef at,
                                                 TokenIndex literal,
                                                 GnuAttributeSet &g)
{
    if (tokens[literal].literal != LiteralKind::StringLiteral)
        return not_supported_because(
            at, "ext.gnu",
            "an abi_tag argument that is not an ordinary string literal");
    OwnedBuffer tag;
    tokens.spelling(literal, tag.get());
    if (tag.size() < 3 || tag.data()[0] != '"')
        return not_supported_because(
            at, "ext.gnu",
            "an abi_tag argument that is empty or has a literal prefix");
    for (size_t i = 1; i + 1 < tag.size(); i++) {
        auto ch = static_cast<unsigned char>(tag.data()[i]);
        if (!(ch == '_' || (ch >= '0' && ch <= '9') ||
              ((ch | 32) >= 'a' && (ch | 32) <= 'z')))
            return not_supported_because(at, "ext.gnu",
                                         "an abi_tag argument with a character "
                                         "not allowed in an identifier");
    }
    if (g.abi_tag) {
        /* two tags: their order in the name is sorted */
        OwnedBuffer before;
        tokens.spelling(g.abi_tag, before.get());
        if (before.size() != tag.size() ||
            memcmp(before.data(), tag.data(), tag.size()))
            return not_supported_because(
                at, "ext.gnu", "a second abi_tag that differs from the first");
    }
    g.abi_tag = literal;
    g.gnu_flags |= GnuFlag::AbiTag;
    return AnalysisResult::WellFormed;
}

/*
 * The attributes of a gnu-attribute-specifier, wherever it is: before a
 * declaration, among its decl-specifiers or after a declarator (GCC
 * applies each to the declaration).  aligned: "The aligned attribute
 * specifies a minimum alignment for the variable or structure field,
 * measured in bytes. When specified, alignment must be an integer constant
 * power of 2.  Specifying no alignment argument implies the ideal
 * alignment for the target." (the target's largest, 16 on aarch64 and
 * x86-64, as clang's).  An attribute analysis has no rule for is
 * unsupported with ext.gnu.
 */
AnalysisResult SemanticAnalysis::gnu_attribute_specifier(SyntaxRef n,
                                                         GnuAttributeSet &g)
{
    /* (standard attributes without effect, or [[noreturn]]:
       leading_gnu_attributes) */
    GnuFlags standard;
    if (n.is(SyntaxKind::AttributeSpecifier) &&
        attributes_as_gnu(n, standard)) {
        g.gnu_flags |= standard;
        return AnalysisResult::WellFormed;
    }
    OwnedArray<SyntaxElement> attributes;
    OwnedArray<SyntaxRef> work;
    work.append(n);
    while (!work.empty()) {
        SyntaxRef next = work.back();
        work.resize(work.size() - 1);
        /* [[gnu::NAME]] (gnu_scoped_attribute_specifier) */
        bool scoped = next.is(SyntaxKind::GnuAttributeSpecifier) &&
                      next.size() &&
                      first_element(next.elements())
                          .is(PreprocessingOpOrPunc::LeftBracket);
        DeclarationTail opening(next, 0);
        uint32_t i = 0;
        SyntaxElement previous;
        for (SyntaxElement c : next.elements()) {
            SyntaxElement before = previous;
            previous = c;
            bool first_part = i++ == 0;
            if (next == n && first_part && c.is_token())
                continue; /* __attribute__ or [ */
            if (scoped) {
                if (c.is(SyntaxKind::AttributeUsingPrefix))
                    continue;
                if (c.is_token() &&
                    (tokens[c.token()].kind ==
                         TokenKind::OperatorOrPunctuator ||
                     is_operator(tokens[c.token() + 1],
                                 PreprocessingOpOrPunc::ColonColon)))
                    continue; /* punctuation, an attribute-namespace */
                if (c.is(SyntaxKind::GnuAttribute)) {
                    attributes.append(c);
                    continue;
                }
                bool gnu_token =
                    c.is_token() &&
                    ((!first_part &&
                      before.is(PreprocessingOpOrPunc::ColonColon)) ||
                     (next.size() > 2 &&
                      opening.third.is(SyntaxKind::AttributeUsingPrefix)));
                if (gnu_token) {
                    attributes.append(c);
                    continue;
                }
                if (attributes_as_gnu(c, standard)) {
                    g.gnu_flags |= standard;
                    continue;
                }
                return not_supported_because(
                    n, "ext.gnu",
                    "an attribute with an effect beside a gnu:: attribute");
            }
            if (c.is(SyntaxKind::GnuAttribute))
                attributes.append(c);
            else if (c.is(SyntaxKind::GnuAttributeList,
                          SyntaxKind::GnuAttributeSpecifier))
                work.append(c);
            else if (c.is(SyntaxKind::AttributeSpecifier) &&
                     attributes_as_gnu(c, standard))
                g.gnu_flags |= standard;
            else if (!c.is_token())
                return not_supported_because(
                    n, "ext.gnu",
                    "an unrecognized element in a GNU attribute specifier");
            else if (tokens[c.token()].kind != TokenKind::OperatorOrPunctuator)
                /* an attribute without arguments: its token (or
                   __attribute__) */
                attributes.append(c);
        }
    }
    /* [ext:microsoft_declspec] (the keyword, extension_keyword::declspec) */
    bool declspec = syntax_parser.extension_keyword_of(
                        tokens[n.first_token()]) == ExtensionKeyword::Declspec;
    const bool ext_vector_allowed =
        g.ext_vector.allowed &&
        tokens.files.behavior.has(Extension::ClangExtVectorType);
    for (SyntaxElement a : attributes) {
        TokenIndex name_token = a.token();
        uint32_t count = a.size();
        if (!a.is_token()) {
            if (!count || !first_element(a.elements()).is_token())
                return not_supported_because(
                    a, "ext.gnu",
                    "a GNU attribute that does not start with a name");
            name_token = first_element(a.elements()).token();
        }
        /* NAME ( argument ... ): the first argument */
        SyntaxElement argument;
        if (!a.is_token() && count > 2)
            argument = first_element(a.elements(2));
        OwnedBuffer spelling;
        tokens.spelling(name_token, spelling.get());
        Optional<const GnuAttributeRule &> rule =
            gnu_attribute_rule_of(spelling.data(), spelling.size());
        if (reading_abi_tag_only &&
            !(rule && rule.value().flag.has(GnuFlag::AbiTag)))
            continue;
        /* [ext:microsoft_declspec] selectany is a COMDAT definition on the
           Microsoft ABI's targets (the general table's ignored one is
           clang's aarch64 and Linux behaviour) */
        if (declspec && tokens.files.behavior.microsoft_abi &&
            spelling.size() == 9 && !memcmp(spelling.data(), "selectany", 9)) {
            for (const GnuAttributeRule &r : microsoft_declspec_rules)
                if (!strcmp(r.name, "selectany"))
                    rule = r;
        }
        SyntaxRef at = n;
        if (!a.is_token())
            at = a;
        if (a.is_token() && ((spelling.size() == 13 &&
                              !memcmp(spelling.data(), "__attribute__", 13)) ||
                             (spelling.size() == 11 &&
                              !memcmp(spelling.data(), "__attribute", 11))))
            continue;
        if (!rule && ext_vector_allowed && count == 4 &&
            spelling_is_ext_vector_type(spelling)) {
            VTRY(r, clang_ext_vector_count(at, argument, g));
            continue;
        }
        /* [ext:clang_matrix_type] (rows, columns): one list, or two
           arguments when a name is among them */
        if (!rule && ext_vector_allowed && spelling_is_matrix_type(spelling) &&
            (count == 4 || count == 6)) {
            SyntaxElement second = a;
            SyntaxElement first = a;
            if (count == 6) {
                first = first_element(a.elements(2));
                second = first_element(a.elements(4));
            } else if (argument.is(SyntaxKind::InitializerList) &&
                       argument.size() == 3) {
                first = first_element(argument.elements(0));
                second = first_element(argument.elements(2));
            } else {
                return ill_formed(at,
                                  "matrix_type attribute takes two arguments",
                                  "ext.clang");
            }
            VTRY(r, clang_matrix_dimensions(at, first, second, g));
            continue;
        }
        if (!rule && declspec)
            for (const GnuAttributeRule &r : microsoft_declspec_rules)
                if (strlen(r.name) == spelling.size() &&
                    !memcmp(r.name, spelling.data(), spelling.size()))
                    rule = r;
        /* clang's align_value(N), a hint about the alignment a pointer's
           value has: ignored in a system header, whose N is a constant it
           allows (<movdirintrin.h>) */
        static constexpr GnuAttributeRule system_hint = {.name = "align_value",
                                                         .flag = {}};
        if (!rule && spelling.size() == 11 &&
            !memcmp(spelling.data(), "align_value", 11) &&
            in_system_header(name_token))
            rule = system_hint;
        /* [impl.clang] one clang does not know itself is ignored, with
           -Wunknown-attributes; its arguments are not analysed */
        /* (asked as clang asks __has_attribute: __name__ is name) */
        const char *bare = spelling.data();
        size_t bare_length = spelling.size();
        if (bare_length > 4 && bare[0] == '_' && bare[1] == '_' &&
            bare[bare_length - 1] == '_' && bare[bare_length - 2] == '_') {
            bare += 2;
            bare_length -= 4;
        }
        /* [ext:gnu_attributes] x86-64 has one calling convention per ABI:
           cdecl, stdcall, fastcall, thiscall and vectorcall name it, as
           attributes or as Microsoft's keywords (__cdecl, _cdecl): "calling
           convention ignored for this target", -Wignored-attributes, in a
           system header silently; on x86 and elsewhere they change code and
           stay refused */
        if (!rule && x86_64_target()) {
            static constexpr std::array ignored_conventions = {
                "cdecl", "stdcall", "fastcall", "thiscall", "vectorcall",
                "ptr64", "ptr32",   "sptr",     "uptr"};
            const char *convention = bare;
            size_t convention_length = bare_length;
            for (int underscores = 0;
                 underscores < 2 && convention_length > 1 && *convention == '_';
                 underscores++) {
                convention++;
                convention_length--;
            }
            for (const char *c : ignored_conventions)
                if (strlen(c) == convention_length &&
                    !memcmp(c, convention, convention_length))
                    rule = system_hint;
        }
        if (!rule && !declspec &&
            !has_gnu_attribute(tokens.files.behavior, bare, bare_length)) {
            OwnedBuffer named;
            common::buffer_append(named.get(), spelling.data(),
                                  spelling.size());
            common::buffer_append(named.get(), "", 1);
            VTRY(r, extension_used(DiagnosticId::SemaUnknownAttributeIgnored,
                                   name_token, named.data()));
            continue;
        }
        if (!rule)
            return not_supported_because(
                at, "ext.gnu", "an unrecognized GNU or __declspec attribute");
        /* [ext.clang] target_version on a function definition at namespace
           scope alone (plain_function_version): not on a template's, a
           member's or a declaration */
        if (spelling.size() == 14 &&
            !memcmp(spelling.data(), "target_version", 14) &&
            (!current_declaration.is(SyntaxKind::FunctionDefinition) ||
             !current_scope.namespace_scope()))
            return not_supported_because(
                at, "ext.clang",
                "a target_version attribute outside a function definition at "
                "namespace scope");
        /* clang's enable_if: the function a candidate only where the
           condition holds; on a constructor template's declarator
           (enable_if_allowed: libc++'s _CmpUnspecifiedParam, which allows
           the literal 0 alone) unchecked, so a call it would refuse is
           accepted; elsewhere a constant true condition (libc++'s
           _LIBCPP_PREFERRED_OVERLOAD) makes the function one of its own,
           preferred over one without (translation-unit.cpp,
           overload-resolution.cpp); any other condition is not analysed */
        if (rule->flag == GnuFlag::EnableIf) {
            if (enable_if_allowed)
                continue;
            SyntaxElement condition;
            if (count == 6) {
                condition = argument;
            } else if (count == 4 && argument.is(SyntaxKind::InitializerList) &&
                       argument.size() == 3) {
                condition = first_element(argument.elements());
            } else {
                return not_supported_because(
                    at, "ext.gnu",
                    "an enable_if attribute without two arguments where "
                    "not allowed");
            }
            /* [impl.clang] a function template's condition on its
               parameters is not evaluated: a call that would choose the
               template is refused (overload resolution) */
            if (enable_if_template_allowed &&
                !constant_true_condition(at, condition)) {
                enable_ifs_unanalysed++;
                g.gnu_flags |= GnuFlag::EnableIf;
                continue;
            }
            if (enable_if_deferral_allowed &&
                !constant_true_condition(at, condition)) {
                DiagnoseIfCondition d;
                d.at = at.first_token();
                d.source = condition;
                pending_enable_ifs.append(d);
                enable_ifs_deferred++;
                g.gnu_flags |= GnuFlag::EnableIf;
                continue;
            }
            bool constant = false, value = false;
            AnalysisResult r =
                bool_constant_expression(at, condition, constant, value);
            enable_if_failed |= r != AnalysisResult::WellFormed;
            VTRY(checked, r);
            if (!constant || !value)
                return not_supported_because(
                    at, "ext.gnu",
                    "an enable_if condition that is not constant true");
            VTRY_SET(r, enable_if_condition_added(condition, g.enable_if));
            g.gnu_flags |= GnuFlag::EnableIf;
            continue;
        }
        if (!strcmp(rule->name, "assume_aligned")) {
            /* clang checks the alignment (a power of two), also per
               specialization: only the one-argument form with a constant
               is accepted */
            uint64_t assumed = 0;
            if (count == 4) {
                VTRY(r, gnu_integer_argument(at, argument, assumed));
            }
            if (!std::has_single_bit(assumed))
                return not_supported_because(
                    at, "ext.gnu",
                    "an assume_aligned attribute that is not one constant "
                    "power of two");
            continue;
        }
        if (rule->flag == GnuFlag::Aligned) {
            uint64_t alignment = 16;
            if (count == 4) {
                VTRY(r, gnu_integer_argument(at, argument, alignment));
                if (!std::has_single_bit(alignment) || alignment > (1u << 28))
                    /* clang: "requested alignment is not a power of 2" */
                    return not_supported_because(
                        at, "ext.gnu",
                        "an aligned attribute whose alignment is not a power "
                        "of two up to 2^28");
            } else if (count > 1 && count != 3) {
                return not_supported_because(
                    at, "ext.gnu",
                    "an aligned attribute with an unrecognized argument form");
            }
            common::keep_max(g.aligned, alignment);
            continue;
        }
        if (rule->flag == GnuFlag::Constructor ||
            rule->flag == GnuFlag::Destructor) {
            /* the priority: an integer constant, 0 to 65535 (clang:
               "'constructor' attribute requires integer constant between 0
               and 65535 inclusive") */
            uint64_t priority = 0;
            if (count == 4) {
                VTRY(r, gnu_integer_argument(at, argument, priority));
                if (priority > 65535)
                    return not_supported_because(
                        at, "ext.gnu",
                        "a constructor or destructor attribute priority above "
                        "65535");
            } else if (count > 1 && count != 3) {
                return not_supported_because(
                    at, "ext.gnu",
                    "a constructor or destructor attribute with an "
                    "unrecognized argument form");
            }
            g.gnu_flags |= rule->flag;
            g.gnu_priority = static_cast<uint32_t>(priority);
            continue;
        }
        if (!strcmp(rule->name, "init_priority")) {
            /* [impl.clang] clang knows no [[gnu::init_priority]]: ignored
               with a warning */
            if (name_token && is_operator(tokens[name_token - 1],
                                          PreprocessingOpOrPunc::ColonColon))
                continue;
            /* an integer constant, 0 to 65535 (clang: "'init_priority'
               attribute requires integer constant between 0 and 65535
               inclusive"); 0 to 100 are "reserved for internal use" (an
               error, except in a system header: libc++'s own objects) */
            uint64_t priority = 0;
            if (count != 4)
                return not_supported_because(
                    at, "ext.gnu",
                    "an init_priority attribute with an unrecognized "
                    "argument form");
            VTRY(r, gnu_integer_argument(at, argument, priority));
            if (priority > 65535)
                return ill_formed(at,
                                  "an init_priority shall be between 0 and "
                                  "65535 inclusive",
                                  "ext.gnu");
            if (priority < 101 && !in_system_header(name_token))
                /* (clang's error, a warning under
                   -Wno-error=init-priority-reserved) */
                return not_supported_because(
                    at, "ext.gnu",
                    "an init_priority below 101 outside a system header");
            if (!priority)
                return not_supported_because(at, "ext.gnu",
                                             "an init_priority of 0");
            g.gnu_priority = static_cast<uint32_t>(priority);
            continue;
        }
        /* clang: "'internal_linkage' attribute takes no arguments" */
        if (rule->flag == GnuFlag::InternalLinkage && count > 3)
            return ill_formed(at,
                              "an internal_linkage attribute takes no "
                              "arguments",
                              "ext.gnu");
        if (rule->flag == GnuFlag::WeakRef || rule->flag == GnuFlag::Alias) {
            /* weakref alone, or weakref or alias with one string literal,
               the target's name ([impl.clang] "expected string literal as
               argument of 'weakref' attribute") */
            const bool string =
                count == 4 && argument.is_token() &&
                tokens[argument.token()].literal == LiteralKind::StringLiteral;
            if (count == 4 && !string)
                return ill_formed(at,
                                  "the argument of a weakref or alias "
                                  "attribute shall be a string literal",
                                  "ext.gnu");
            if (count != 4 && (count > 1 || rule->flag == GnuFlag::Alias))
                return not_supported_because(
                    at, "ext.gnu",
                    "a weakref or alias attribute of an unrecognized form");
            g.gnu_flags |= rule->flag;
            if (string)
                g.gnu_flags |= GnuFlag::Alias;
            continue;
        }
        if (rule->flag == GnuFlag::Cleanup) {
            VTRY(r, gnu_cleanup_function(at, a, count, g));
            continue;
        }
        if (rule->flag == GnuFlag::Mode) {
            /* one identifier: the mode */
            if (count != 4 || !argument.is_token() ||
                tokens[argument.token()].kind != TokenKind::Identifier ||
                g.mode)
                return not_supported_because(
                    at, "ext.gnu",
                    "a mode attribute without one mode name, or a second mode "
                    "attribute");
            g.mode = argument.token();
            g.gnu_flags |= GnuFlag::Mode;
            continue;
        }
        if (rule->flag == GnuFlag::VectorSize) {
            uint64_t bytes = 0;
            if (count != 4 || g.vector_bytes)
                return not_supported_because(
                    at, "ext.gnu",
                    "a vector_size attribute without one argument, or a second "
                    "vector_size");
            VTRY(r, gnu_integer_argument(at, argument, bytes));
            if (!bytes)
                return ill_formed(at, "zero vector size", "ext.gnu");
            g.vector_bytes = bytes;
            g.gnu_flags |= GnuFlag::VectorSize;
            continue;
        }
        if (rule->flag == GnuFlag::Section) {
            /* one ordinary string-literal: "section-name" */
            if (count != 4 || !argument.is_token() ||
                tokens[argument.token()].literal != LiteralKind::StringLiteral)
                return not_supported_because(
                    at, "ext.gnu",
                    "a section attribute whose argument is not an ordinary "
                    "string literal");
            OwnedBuffer name;
            tokens.spelling(argument.token(), name.get());
            if (name.size() < 2 || name.data()[0] != '"' ||
                memchr(name.data(), '\\', name.size()))
                return not_supported_because(at, "ext.gnu",
                                             "a section attribute name with a "
                                             "literal prefix or an escape");
            g.section = argument.token();
            g.gnu_flags |= GnuFlag::Section;
            continue;
        }
        if (rule->flag == GnuFlag::DefaultVisibility) {
            OwnedBuffer value;
            if (count == 4 && argument.is_token())
                tokens.spelling(argument.token(), value.get());
            if (value.size() == 9 && !memcmp(value.data(), "\"default\"", 9)) {
                /* (the last visibility attribute decides) */
                if (strcmp(rule->name, "type_visibility")) {
                    g.gnu_flags -= gnu_symbol_visibility_flags;
                    g.gnu_flags |= GnuFlag::DefaultVisibility;
                } else {
                    g.gnu_flags |= gnu_type_visibility_default;
                }
                continue;
            }
            /* visibility("hidden") on a function or variable (the
               declaration's kind decides where it is allowed);
               type_visibility's is a class's.  [impl.clang]: "internal" is
               hidden */
            bool type_visibility = !strcmp(rule->name, "type_visibility");
            common::buffer_append(value.get(), "", 1);
            GnuFlags asked;
            if (!strcmp(value.data(), "\"hidden\"") ||
                !strcmp(value.data(), "\"internal\""))
                asked = GnuFlag::HiddenVisibility;
            else if (!strcmp(value.data(), "\"protected\""))
                asked = GnuFlag::ProtectedVisibility;
            if (type_visibility || !asked)
                return not_supported_because(
                    at, "ext.gnu",
                    "a type_visibility attribute other than default");
            g.gnu_flags -= gnu_symbol_visibility_flags;
            g.gnu_flags |= asked;
            continue;
        }
        if (rule->flag == GnuFlag::AbiTag) {
            if (count != 4 || !argument.is_token())
                return not_supported_because(
                    at, "ext.gnu",
                    "an abi_tag attribute without exactly one argument");
            VTRY(r, add_gnu_abi_tag(at, argument.token(), g));
            continue;
        }
        if (rule->flag == GnuFlag::DiagnoseIf) {
            VTRY(r, diagnose_if_attribute(at, a, count));
            g.gnu_flags |= GnuFlag::DiagnoseIf;
            continue;
        }
        if (rule->flag == GnuFlag::Unavailable) {
            /* at most one ordinary string-literal, the message */
            if (count > 1 && count != 3 &&
                (count != 4 || !argument.is_token() ||
                 tokens[argument.token()].literal !=
                     LiteralKind::StringLiteral))
                return not_supported_because(
                    at, "ext.gnu",
                    "an unavailable attribute whose argument is not one string "
                    "literal");
            g.gnu_flags |= GnuFlag::Unavailable;
            continue;
        }
        /* the others take no arguments analysis has rules for (format's
           and nonnull's say nothing to code generation) */
        if (rule->flag == GnuFlag::Nonnull) {
            if (count <= 1 || count == 3) {
                g.gnu_flags |= GnuFlag::NonnullAll;
            } else {
                g.gnu_flags |= GnuFlag::Nonnull;
                bool separator = false;
                for (SyntaxElement part : a.elements(2)) {
                    bool skipped = separator;
                    separator = !separator;
                    if (!skipped && part.is_token() &&
                        tokens[part.token()].literal ==
                            LiteralKind::IntegerLiteral) {
                        uint64_t val = 0;
                        if (gnu_integer_argument(at, part, val) ==
                                AnalysisResult::WellFormed &&
                            val >= 1 && val <= 64)
                            g.nonnull_mask |= uint64_t{1} << (val - 1);
                    }
                }
            }
            continue;
        }
        /* [ext:microsoft_declspec] property's arguments name its accessors:
           get=NAME and put=NAME, comma-separated */
        if (rule->flag == GnuFlag::MsProperty && !property_accessors(a))
            return not_supported_because(
                at, "ext.gnu",
                "a property attribute without get=NAME or put=NAME alone");
        if (count > 1 && rule->flag && rule->flag != GnuFlag::MsProperty &&
            !(rule->flag == GnuFlag::InternalLinkage && count == 3) &&
            rule->flag != GnuFlag::PassObjectSize)
            return not_supported_because(at, "ext.gnu",
                                         "an argument on a GNU attribute that "
                                         "has no rules for arguments");
        g.gnu_flags |= rule->flag;
    }
    return AnalysisResult::WellFormed;
}

/* property(get=NAME), property(put=NAME) or both, as clang requires */
bool SemanticAnalysis::property_accessors(SyntaxRef a) const
{
    const TokenIndex end = a.end_token();
    TokenIndex t = a.first_token() + 1;
    if (!(t < end))
        return false;
    bool got = false, put = false;
    for (;;) {
        /* "(" or "," before each, then get or put, "=" and a name */
        t = t + 1;
        if (!(t + 3 < end) || tokens[t].kind != TokenKind::Identifier ||
            tokens[t + 2].kind != TokenKind::Identifier)
            return false;
        OwnedBuffer key, equals, after;
        tokens.spelling(t, key.get());
        tokens.spelling(t + 1, equals.get());
        tokens.spelling(t + 3, after.get());
        if (key.size() != 3 ||
            (memcmp(key.data(), "get", 3) && memcmp(key.data(), "put", 3)) ||
            equals.size() != 1 || equals.data()[0] != '=' || after.size() != 1)
            return false;
        /* (each kind once) */
        if (key.data()[0] == 'g') {
            if (got)
                return false;
            got = true;
        } else {
            if (put)
                return false;
            put = true;
        }
        t = t + 3;
        if (after.data()[0] == ')')
            return true;
        if (after.data()[0] != ',')
            return false;
    }
}

/* an attribute's argument that is an integer constant expression */
AnalysisResult SemanticAnalysis::gnu_integer_argument(SyntaxRef at,
                                                      SyntaxElement argument,
                                                      uint64_t &value)
{
    ExpressionMeaning e;
    VTRY(r, expression(argument, e));
    /* converted to a prvalue ([expr.const]/8): a constexpr variable's
       value */
    VTRY_SET(r, operand_value(at, e));
    if (!is_integral(e.type) || e.category != ValueCategory::Prvalue)
        return not_supported_because(
            at, "ext.gnu",
            "a GNU attribute integer argument that is not an integral prvalue");
    bool constant = false;
    VTRY_SET(r, constant_expression(at, e, constant));
    if (!constant)
        return not_supported_because(
            at, "ext.gnu",
            "a GNU attribute integer argument that is not a constant");
    value = e.value;
    return AnalysisResult::WellFormed;
}

/*
 * cleanup (GCC manual 6.34.1, Common Variable Attributes): "The cleanup
 * attribute runs a function when the variable goes out of scope.  This
 * attribute can only be applied to auto function scope variables; it may
 * not be applied to parameters or variables with static storage duration.
 * The function must take one parameter, a pointer to a type compatible
 * with the variable.  The return value of the function (if any) is
 * ignored."  The argument is the unqualified name of one function that is
 * not overloaded (clang: "'cleanup' argument not a function" otherwise);
 * where the variable is automatic and what the function takes is checked
 * where the declaration is.
 */
AnalysisResult SemanticAnalysis::gnu_cleanup_function(SyntaxRef at,
                                                      SyntaxElement a,
                                                      uint32_t count,
                                                      GnuAttributeSet &g)
{
    SyntaxElement argument;
    if (count == 4)
        argument = first_element(a.elements(2));
    if (count != 4 || !argument.is_token() ||
        tokens[argument.token()].kind != TokenKind::Identifier || g.gnu_cleanup)
        return not_supported_because(at, "ext.gnu",
                                     "a cleanup attribute without one function "
                                     "name, or a second cleanup");
    LookupResult found = lookup_unqualified(tokens.identifier(argument.token()),
                                            LookupFilter::Any);
    if (!found.entity || found.unknown || found.ambiguous ||
        entity_table[found.entity].kind != Entity::Kind::Function ||
        (!entity_table[found.entity].enclosing.is_global() &&
         entity_table[entity_table[found.entity].enclosing].kind ==
             Entity::Kind::ClassType))
        /* (a member function needs an object: not GCC's cleanup) */
        return not_supported_because(
            at, "ext.gnu",
            "a cleanup attribute naming something that is not a usable "
            "non-member function");
    OwnedArray<sema::Function> set;
    overload_set(function_or_none(index_of(found.entity)), set);
    if (set.size() != 1)
        return not_supported_because(
            at, "ext.gnu", "a cleanup attribute naming an overloaded function");
    g.gnu_cleanup = as_function(index_of(found.entity));
    g.gnu_flags |= GnuFlag::Cleanup;
    return AnalysisResult::WellFormed;
}

/* a cleanup function takes one parameter, a pointer ("a pointer to a type
   compatible with the variable": the conversion is C's) */
bool SemanticAnalysis::gnu_cleanup_takes_pointer(sema::Function function) const
{
    TypeIndex f = entity_table[function].type.unqualified();
    return type_table[f].kind == Type::Kind::Function &&
           type_table[f].parameter_count == 1 &&
           type_table[type_table.parameters(f)[0].unqualified()].kind ==
               Type::Kind::Pointer;
}

/*
 * mode (GCC manual 6.39.1, Common Variable Attributes): "This attribute
 * specifies the data type for the declaration—whichever type corresponds
 * to the mode mode.  This in effect lets you request an integer or
 * floating-point type according to its width."  The integer modes QI, HI,
 * SI, DI and TI (8 to 128 bits) of an integer type, which keep its
 * signedness (<sys/types.h>'s int8_t), and byte, word and pointer; the floating-point and
 * complex modes of a floating-point or complex type: SF and DF (float and
 * double), XF (long double, x87), TF (binary128: long double where that
 * is binary128, else __float128), and the complex modes SC, DC, XC and TC
 * of them; with or without the underscores around the name.
 */
AnalysisResult SemanticAnalysis::gnu_mode_type(SyntaxRef at, TokenIndex mode,
                                               QualifiedType &type)
{
    OwnedBuffer spelling;
    tokens.spelling(mode, spelling.get());
    const char *name = spelling.data();
    size_t length = spelling.size();
    if (length > 4 && name[0] == '_' && name[1] == '_' &&
        name[length - 1] == '_' && name[length - 2] == '_') {
        name += 2;
        length -= 4;
    }
    /* byte, word and pointer name an integer mode by the target's widths
       (word and pointer: those of a pointer; unwind_word too) */
    const char *spelled = name;
    if (length == 4 && !memcmp(name, "byte", 4))
        spelled = "QI";
    else if ((length == 4 && !memcmp(name, "word", 4)) ||
             (length == 7 && !memcmp(name, "pointer", 7)) ||
             (length == 11 && !memcmp(name, "unwind_word", 11))) {
        spelled = "SI";
        if (pointer_size() == 8)
            spelled = "DI";
    } else if (length != 2) {
        return not_supported_because(
            at, "ext.gnu", "a mode attribute with an unrecognized mode name");
    }
    name = spelled;
    FundamentalType integer = fundamental_of(type);
    if (type_table[type.unqualified()].kind == Type::Kind::Fundamental &&
        fundamental_type_is_integral(integer) &&
        integer != FundamentalType::Bool && name[1] == 'I') {
        const ImplementationDefinedBehavior &b = tokens.files.behavior;
        bool negative = fundamental_type_is_signed(b, integer);
        FundamentalType t = FundamentalType::None;
        switch (name[0]) {
        case 'Q':
            t = FundamentalType::UnsignedChar;
            if (negative)
                t = FundamentalType::SignedChar;
            break;
        case 'H':
            t = FundamentalType::UnsignedShortInt;
            if (negative)
                t = FundamentalType::ShortInt;
            break;
        case 'S':
            t = FundamentalType::UnsignedInt;
            if (negative)
                t = FundamentalType::Int;
            break;
        case 'D':
            /* 64 bits: long where it has them, as clang's int64_t */
            if (b.long_width == 64) {
                t = FundamentalType::UnsignedLongInt;
                if (negative)
                    t = FundamentalType::LongInt;
            } else {
                t = FundamentalType::UnsignedLongLongInt;
                if (negative)
                    t = FundamentalType::LongLongInt;
            }
            break;
        case 'T':
            t = FundamentalType::UnsignedInt128;
            if (negative)
                t = FundamentalType::Int128;
            break;
        default:
            return not_supported_because(
                at, "ext.gnu",
                "a mode attribute with an unrecognized integer mode");
        }
        type = QualifiedType::make(type_table.fundamental(t), type.cv());
        return AnalysisResult::WellFormed;
    }
    const Type::Kind kind = type_table[type.unqualified()].kind;
    QualifiedType base = type;
    if (kind == Type::Kind::Complex)
        base = type_table[type.unqualified()].operand;
    if (!fundamental_type_is_floating(fundamental_of(base)) &&
        fundamental_of(base) != FundamentalType::Float128)
        return not_supported_because(at, "ext.gnu",
                                     "a floating mode attribute on a type that "
                                     "is not floating or complex");
    /* the second letter C says complex, F real */
    bool complex = name[1] == 'C';
    if (!complex && name[1] != 'F')
        return not_supported_because(
            at, "ext.gnu",
            "a mode attribute whose mode is neither float nor complex float");
    if (complex != (kind == Type::Kind::Complex))
        return not_supported_because(
            at, "ext.gnu",
            "a mode attribute that changes between real and complex");
    FundamentalType t = FundamentalType::None;
    switch (name[0]) {
    case 'S':
        t = FundamentalType::Float;
        break;
    case 'D':
        t = FundamentalType::Double;
        break;
    case 'X':
        if (tokens.files.behavior.long_double_fraction_bits != 63)
            return not_supported_because(
                at, "ext.gnu",
                "an XF or XC mode where long double is not the x87 format");
        t = FundamentalType::LongDouble;
        break;
    case 'T':
        t = FundamentalType::Float128;
        if (tokens.files.behavior.long_double_fraction_bits == 112)
            t = FundamentalType::LongDouble;
        break;
    default:
        return not_supported_because(
            at, "ext.gnu",
            "a mode attribute with an unrecognized floating mode size");
    }
    TypeIndex made = type_table.fundamental(t);
    if (complex)
        made = type_table.complex_of(QualifiedType::make(made, cv_none));
    type = QualifiedType::make(made, type.cv());
    return AnalysisResult::WellFormed;
}

/*
 * [impl.clang] clang mangles an enable_if condition as the expression
 * written (__enable_if__(1, "") is Li1E): its terms in prefix order,
 * [abi:expressions]' order.  Parentheses are not mangled; sizeof and
 * alignof of what is no template parameter's are their values, of type
 * bool where converted to bool (boolean).
 */
AnalysisResult SemanticAnalysis::enable_if_condition_terms(SyntaxElement e,
                                                           bool boolean)
{
    EnableIfTerm term;
    std::array<SyntaxElement, 3> operands;
    uint32_t count = 0;
    bool valued = false, size_or_alignment = false;
    /* the operands converted to bool, a bit each */
    uint32_t boolean_operands = 0;
    if (!e.is_token() && e.is(SyntaxKind::PostfixExpression) && e.size() >= 3 &&
        first_element(e.elements(1)).is(PreprocessingOpOrPunc::LeftParenthesis))
        return enable_if_call_terms(e);
    SyntaxElement first, second, third;
    if (!e.is_token()) {
        DeclarationTail parts(SyntaxRef(e), 0);
        first = parts.first;
        second = parts.second;
        third = parts.third;
    }
    if (e.is(SyntaxKind::PrimaryExpression) && e.size() == 3 &&
        first.is(PreprocessingOpOrPunc::LeftParenthesis))
        return enable_if_condition_terms(second, boolean);
    if (e.is(SyntaxKind::UnaryExpression) &&
        (first.is(StandardKeyword::Sizeof) ||
         first.is(StandardKeyword::Alignof))) {
        valued = true;
        size_or_alignment = true;
    } else if (e.is(SyntaxKind::UnaryExpression) && e.size() == 2) {
        if (first.is(PreprocessingOpOrPunc::Exclamation))
            boolean_operands = 1;
        term.kind = EnableIfTerm::Kind::PrefixOperator;
        term.op = first;
        operands[count++] = second;
    } else if (e.is(SyntaxKind::ConditionalExpression) && e.size() == 5) {
        term.kind = EnableIfTerm::Kind::Conditional;
        boolean_operands = 1;
        operands[count++] = first;
        operands[count++] = third;
        operands[count++] = last_element(e.elements());
    } else if (!e.is_token() && e.size() == 3 &&
               (e.is(SyntaxKind::AdditiveExpression,
                     SyntaxKind::MultiplicativeExpression,
                     SyntaxKind::ShiftExpression,
                     SyntaxKind::RelationalExpression,
                     SyntaxKind::EqualityExpression) ||
                e.is(SyntaxKind::AndExpression,
                     SyntaxKind::ExclusiveOrExpression,
                     SyntaxKind::InclusiveOrExpression,
                     SyntaxKind::LogicalAndExpression,
                     SyntaxKind::LogicalOrExpression))) {
        term.kind = EnableIfTerm::Kind::BinaryOperator;
        term.op = second;
        if (e.is(SyntaxKind::LogicalAndExpression,
                 SyntaxKind::LogicalOrExpression))
            boolean_operands = 3;
        operands[count++] = first;
        operands[count++] = third;
    } else if (e.is_token() || e.is(SyntaxKind::QualifiedId)) {
        /* a literal or a name */
        valued = true;
    }
    if (valued) {
        ExpressionMeaning m;
        unevaluated++;
        AnalysisResult r = expression(e, m);
        unevaluated--;
        if (r != AnalysisResult::WellFormed)
            return r;
        const struct Type record = type_table[m.type.unqualified()];
        bool integral = record.kind == Type::Kind::Fundamental &&
                        fundamental_type_is_integral(record.fundamental);
        bool enumeration = record.kind == Type::Kind::Enumeration;
        uint32_t position = 0;
        for (uint32_t i = 0; i < condition_parameter_count && m.entity; i++)
            if (diagnose_if_parameters[condition_first_parameter + i] ==
                m.entity)
                position = i + 1;
        if (position) {
            term.kind = EnableIfTerm::Kind::Parameter;
            term.value = position;
        } else if (m.entity &&
                   (entity_table[m.entity].kind == Entity::Kind::Variable ||
                    entity_table[m.entity].kind == Entity::Kind::Function)) {
            term.kind = EnableIfTerm::Kind::External;
            term.entity = index_of(m.entity);
        } else if (m.category == ValueCategory::Prvalue &&
                   m.evaluation == Constness::Constant &&
                   (integral || enumeration)) {
            term.kind = EnableIfTerm::Kind::Literal;
            term.type = QualifiedType::make(m.type.unqualified(), cv_none);
            FundamentalType held = record.fundamental;
            if (enumeration)
                held = as_enumeration(m.type)->underlying();
            common::Int128 value =
                integer_value(tokens.files.behavior, held, m.value);
            if (size_or_alignment && boolean) {
                term.type = QualifiedType::make(
                    type_table.fundamental(FundamentalType::Bool), cv_none);
                value = value != 0;
            }
            term.negative = value < 0;
            if (term.negative)
                value = -value;
            term.value = static_cast<uint64_t>(value);
        }
    }
    enable_if_terms.append(term);
    for (uint32_t i = 0; i < count; i++) {
        VTRY(r,
             enable_if_condition_terms(operands[i], boolean_operands >> i & 1));
    }
    return AnalysisResult::WellFormed;
}

/* [abi:expressions] cl <expression>+ E: a call of a function named, the
   function the analysis chose, then the arguments as written */
AnalysisResult SemanticAnalysis::enable_if_call_terms(SyntaxElement e)
{
    ExpressionMeaning m;
    unevaluated++;
    AnalysisResult r = expression(e, m);
    unevaluated--;
    if (r != AnalysisResult::WellFormed)
        return r;
    EnableIfTerm term, callee;
    if (m.node && semantics[m.node].kind == SemanticNode::Kind::Call) {
        SemanticIndex named =
            semantics[m.node].as<SemanticNode::Kind::Call>().callee();
        if (named && semantics[named].kind == SemanticNode::Kind::Entity &&
            semantics[named].declared_a().entity().kind ==
                Entity::Kind::Function &&
            !semantics[named].declared_a().entity().nonstatic_member) {
            term.kind = EnableIfTerm::Kind::Call;
            callee.kind = EnableIfTerm::Kind::External;
            callee.entity = semantics[named].entity_a();
        }
    }
    enable_if_terms.append(term);
    if (term.kind != EnableIfTerm::Kind::Call)
        return AnalysisResult::WellFormed;
    enable_if_terms.append(callee);
    SyntaxElement list = first_element(e.elements(2));
    if (!list.is(PreprocessingOpOrPunc::RightParenthesis)) {
        if (!list.is_token() && list.is(SyntaxKind::InitializerList)) {
            bool separator = false;
            for (SyntaxElement part : list.elements()) {
                bool skipped = separator;
                separator = !separator;
                if (skipped)
                    continue;
                VTRY(one, enable_if_condition_terms(part, false));
            }
        } else {
            VTRY(one, enable_if_condition_terms(list, false));
        }
    }
    EnableIfTerm end;
    end.kind = EnableIfTerm::Kind::ArgumentEnd;
    enable_if_terms.append(end);
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::enable_if_condition_added(SyntaxElement condition,
                                            uint32_t &chain)
{
    EnableIfCondition added;
    added.previous = chain;
    added.first = enable_if_terms.size();
    VTRY(r, enable_if_condition_terms(condition, true));
    added.count = enable_if_terms.size() - added.first;
    enable_if_chains.append(added);
    chain = enable_if_chains.size();
    return AnalysisResult::WellFormed;
}

uint32_t SemanticAnalysis::enable_if_joined(uint32_t first, uint32_t second)
{
    if (!first)
        return second;
    if (!second || first == second)
        return first;
    EnableIfCondition added = enable_if_chains[second - 1];
    added.previous = enable_if_joined(first, added.previous);
    enable_if_chains.append(added);
    return enable_if_chains.size();
}

/* ... among (or before) a decl-specifier-seq */
AnalysisResult SemanticAnalysis::gnu_attribute_specifier(SyntaxRef n,
                                                         Specified &s)
{
    const uint64_t vector_before = s.vector_bytes;
    AnalysisResult r =
        gnu_attribute_specifier(n, static_cast<GnuAttributeSet &>(s));
    if (s.mode || (s.vector_bytes != vector_before && !s.vector_size_allowed))
        /* the mode of a decl-specifier's attribute, and vector_size outside
           the decl-specifier-seq: not analysed */
        return not_supported_because(
            n, "ext.gnu",
            "a mode or vector_size attribute among the decl-specifiers");
    if (s.gnu_flags.has(GnuFlag::MsThread))
        s.c11_thread_local = true;
    return r;
}

AnalysisResult
SemanticAnalysis::leading_gnu_attribute_set(SyntaxRef declaration,
                                            GnuAttributeSet &g)
{
    uint32_t left = leading_gnu_attributes(declaration);
    for (SyntaxElement part : declaration.elements()) {
        if (!left--)
            break;
        VTRY(r, gnu_attribute_specifier(part, g));
    }
    return AnalysisResult::WellFormed;
}

void SemanticAnalysis::join_gnu_attributes(GnuAttributeSet &declarator,
                                           const GnuAttributeSet &declaration)
{
    common::keep_max(declarator.aligned, declaration.aligned);
    declarator.gnu_flags |= declaration.gnu_flags;
    if (!declarator.section)
        declarator.section = declaration.section;
    if (!declarator.abi_tag)
        declarator.abi_tag = declaration.abi_tag;
    if (!declarator.gnu_priority)
        declarator.gnu_priority = declaration.gnu_priority;
    if (!declarator.gnu_cleanup)
        declarator.gnu_cleanup = declaration.gnu_cleanup;
    declarator.nonnull_mask |= declaration.nonnull_mask;
    declarator.enable_if =
        enable_if_joined(declaration.enable_if, declarator.enable_if);
    if (!declarator.ext_vector.given())
        declarator.ext_vector = declaration.ext_vector;
}

void SemanticAnalysis::set_gnu_attributes(sema::FunctionOrVariable e,
                                          const GnuAttributeSet &g,
                                          GnuFlags kept)
{
    Entity &x = entity_table[e];
    x.gnu_flags |= g.gnu_flags & kept;
    if (g.nonnull_mask)
        entity_table.set(x, &EntityDetails::nonnull_mask,
                         x.details().nonnull_mask | g.nonnull_mask);
    if (g.enable_if)
        entity_table.set(x, &EntityDetails::enable_if, g.enable_if);
    if (g.gnu_flags & kept & (GnuFlag::Constructor | GnuFlag::Destructor))
        entity_table.set(x, &EntityDetails::gnu_priority, g.gnu_priority);
    if (g.section)
        entity_table.set(x, &EntityDetails::section, g.section);
    if (g.abi_tag)
        x.abi_tag = g.abi_tag;
    if (g.aligned > x.details().alignment)
        entity_table.set(x, &EntityDetails::alignment,
                         static_cast<uint32_t>(g.aligned));
}

AnalysisResult
SemanticAnalysis::refuse_unapplied_attributes(SyntaxRef at,
                                              const GnuAttributeSet &g)
{
    const GnuFlags unapplied =
        GnuFlag::PreserveMost | GnuFlag::PreserveAll | GnuFlag::Weak |
        GnuFlag::Used | GnuFlag::Section | GnuFlag::Packed | GnuFlag::Aligned |
        GnuFlag::Mode | GnuFlag::VectorSize | GnuFlag::Constructor |
        GnuFlag::Destructor | GnuFlag::Cleanup | GnuFlag::WeakImport |
        GnuFlag::WeakRef | GnuFlag::Alias;
    if (g.gnu_flags.any(unapplied) || g.section || g.aligned)
        return not_supported_because(
            at, "ext.gnu",
            "a symbol or layout attribute on a friend, a special member or "
            "a lambda");
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::refuse_unapplied_leading_attributes(SyntaxRef declaration)
{
    GnuAttributeSet g;
    VTRY(r, leading_gnu_attribute_set(declaration, g));
    return refuse_unapplied_attributes(declaration, g);
}

} // namespace cplusplus
