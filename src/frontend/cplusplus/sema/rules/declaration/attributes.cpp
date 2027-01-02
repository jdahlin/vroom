/*
 * attributes.cpp: [dcl.attr] the attributes of a declaration or a type,
 * and what each attribute-token means.
 *
 *     attribute-specifier-seq:
 *         attribute-specifier-seq_opt attribute-specifier
 *
 * [dcl.attr.grammar]/5: "Each attribute-specifier-seq is said to appertain
 * to some entity or statement, identified by the syntactic context where
 * it appears"; /6: an attribute-token the implementation does not know is
 * ignored, which the parser does (as clang, with a warning), so each
 * attribute here is one clang knows: one with no row is one that changes
 * what is generated or laid out, and is refused.
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :rules_statement;
import :rules_template;
import :rules_declaration;
import :rules_expression;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

using Namespace = SourceReader::AttributeNamespace;

constexpr uint8_t scope_bit(Namespace n)
{
    return static_cast<uint8_t>(1u << static_cast<unsigned>(n));
}
constexpr uint16_t subject_bit(AttributeSubject s)
{
    return static_cast<uint16_t>(1u << static_cast<unsigned>(s));
}

static constexpr uint8_t standard = scope_bit(Namespace::None);
static constexpr uint8_t vendor =
    scope_bit(Namespace::Gnu) | scope_bit(Namespace::Clang);
static constexpr uint16_t anything = 0xffff;
static constexpr uint16_t function = subject_bit(AttributeSubject::Function);
/* [dcl.attr.deprecated]/2, [dcl.attr.unused]/2: "a class, a typedef-name,
   a variable, a non-static data member, a function, ..., an enumeration"
   (a parameter is a variable) */
static constexpr uint16_t declared_entities =
    function | subject_bit(AttributeSubject::Variable) |
    subject_bit(AttributeSubject::DataMember) |
    subject_bit(AttributeSubject::Parameter) |
    subject_bit(AttributeSubject::Class) |
    subject_bit(AttributeSubject::Enumeration) |
    subject_bit(AttributeSubject::Enumerator);

constexpr AttributeRule rule(const char *identifier, AttributeMeaning meaning,
                             uint8_t scopes, uint16_t subjects,
                             const char *applies_to, const char *subclause,
                             bool elsewhere_ignored = false)
{
    return {.identifier = identifier,
            .meaning = meaning,
            .scopes = scopes,
            .subjects = subjects,
            .applies_to = applies_to,
            .elsewhere_ignored = elsewhere_ignored,
            .subclause = subclause};
}

/* an implementation's attribute that changes nothing generated or laid
   out ([dcl.attr.grammar]/6: "the behavior is implementation-defined",
   here GCC's and clang's) */
constexpr AttributeRule hint(const char *identifier)
{
    return rule(identifier, AttributeMeaning::Hint, vendor, anything, "",
                "dcl.attr.grammar");
}

/* clang's thread safety attributes that name a lock: a hint, whose
   arguments are looked up when it is a parameter's */
constexpr AttributeRule names_lock(const char *identifier)
{
    return rule(identifier, AttributeMeaning::NamesLock, vendor, anything, "",
                "dcl.attr.grammar");
}

/* GNU's attribute that asks `asked` of a function (Retain: of a variable
   too) */
constexpr AttributeRule request(const char *identifier, SymbolRequest asked)
{
    AttributeRule r = rule(identifier, AttributeMeaning::Request, vendor,
                           anything, "", "ext:gnu_attributes", true);
    r.request = asked;
    return r;
}

static constexpr auto rules = std::to_array<AttributeRule>({
    /* [dcl.attr.depend]/1, [dcl.attr.deprecated]/1, [dcl.attr.unused]/1,
       [dcl.attr.nodiscard]/1, [dcl.attr.noreturn]/1: each a diagnostic or
       a promise; P2156R1's "at most once in each attribute-list", removed
       in C++23 and by implementations in every edition, is not checked */
    rule("carries_dependency", AttributeMeaning::Hint, standard,
         function | subject_bit(AttributeSubject::Parameter),
         "parameters, Objective-C methods, and functions", "dcl.attr.depend"),
    rule("deprecated", AttributeMeaning::Deprecated, standard | vendor,
         declared_entities | subject_bit(AttributeSubject::Namespace),
         "variables, functions, classes, enums, and namespaces",
         "dcl.attr.deprecated", true),
    rule("maybe_unused", AttributeMeaning::Hint, standard, declared_entities,
         "variables, value declarations, non-static data members, types, "
         "enums, enumerators, labels, non-static data members, Objective-C "
         "methods, functions, and function pointers",
         "dcl.attr.unused", true),
    rule("nodiscard", AttributeMeaning::Discard, standard,
         function | subject_bit(AttributeSubject::Class) |
             subject_bit(AttributeSubject::Enumeration),
         "Objective-C methods, enums, structs, unions, classes, functions, "
         "function pointers, and typedefs",
         "dcl.attr.nodiscard", true),
    rule("noreturn", AttributeMeaning::Hint, standard | vendor, function,
         "functions", "dcl.attr.noreturn"),
    rule("no_unique_address", AttributeMeaning::NoUniqueAddress, standard,
         subject_bit(AttributeSubject::DataMember),
         "non-bit-field non-static data members", "dcl.attr.nouniqueaddr"),
    rule("no_unique_address", AttributeMeaning::NoUniqueAddress,
         scope_bit(Namespace::Msvc), subject_bit(AttributeSubject::DataMember),
         "non-bit-field non-static data members", "dcl.attr.nouniqueaddr"),
    /* [dcl.attr.fallthrough]/1 (also clang's and GCC's), [dcl.attr.likelihood]/1:
       of statements (statements.h) */
    rule("fallthrough", AttributeMeaning::Fallthrough, standard | vendor,
         subject_bit(AttributeSubject::Statement), "empty statements",
         "dcl.attr.fallthrough"),
    rule("likely", AttributeMeaning::Likely, standard,
         subject_bit(AttributeSubject::Statement), "statements",
         "dcl.attr.likelihood"),
    rule("unlikely", AttributeMeaning::Unlikely, standard,
         subject_bit(AttributeSubject::Statement), "statements",
         "dcl.attr.likelihood"),
    rule("assume", AttributeMeaning::Assume, standard | vendor,
         subject_bit(AttributeSubject::Statement), "empty statements",
         "ext:clang_later_edition_features"),
    rule("visibility", AttributeMeaning::Visibility, vendor, anything, "",
         "ext:gnu_attributes"),
    rule("using_if_exists", AttributeMeaning::UsingIfExists, vendor, anything,
         "named declarations, types, and value declarations",
         "namespace.udecl"),
    rule("abi_tag", AttributeMeaning::AbiTag, vendor, anything, "",
         "abi:mangle.abi-tag"),
    /*
     * What changes nothing sema or the code generator does, by reason.
     *
     * Asks for a warning (-Wunused, -Wformat, -Wnonnull, ...: sema has none
     * of them), or promises what the caller or the optimizer may assume and
     * vcc does not: a promise not used is no error.
     */
    hint("unused"),
    hint("nonnull"),
    hint("returns_nonnull"),
    hint("alloc_size"),
    hint("alloc_align"),
    hint("malloc"),
    hint("malloc_span"),
    rule("pure", AttributeMeaning::Pure, vendor, anything, "",
         "ext:gnu_attributes"),
    rule("const", AttributeMeaning::Const, vendor, anything, "",
         "ext:gnu_attributes"),
    hint("leaf"),
    rule("warn_unused_result", AttributeMeaning::Discard, vendor, anything, "",
         "dcl.attr.grammar"),
    rule("warn_unused", AttributeMeaning::Discard, vendor, anything, "",
         "dcl.attr.grammar"),
    rule("format", AttributeMeaning::Format, vendor, anything, "",
         "ext:gnu_attributes"),
    hint("format_arg"),
    hint("modular_format"),
    hint("sentinel"),
    hint("access"),
    hint("nonstring"),
    hint("noderef"),
    hint("flag_enum"),
    hint("enum_extensibility"),
    hint("lifetimebound"),
    hint("unsafe_buffer_usage"),
    hint("require_explicit_initialization"),
    hint("enforce_read_only_placement"),
    hint("reinitializes"),
    rule("may_alias", AttributeMeaning::MayAlias, vendor, anything, "",
         "ext:gnu_attributes"),
    hint("noescape"),
    hint("assume_aligned"),
    hint("align_value"),
    /* (a static or thread variable is destroyed at exit in any case) */
    hint("always_destroy"),
    /* (vcc has no pointer authentication and no pointer field protection: no
       pointer is signed) */
    rule("ptrauth_vtable_pointer", AttributeMeaning::VtableSigning, vendor,
         anything, "", "dcl.attr.grammar"),
    hint("no_field_protection"),
    hint("restrict"),
    hint("noalias"),
    hint("allocator"),
    hint("callback"),
    /* How a function is optimized, not what it does: for size (minsize),
       with its callees inlined (flatten, as far as the inliner's limits
       go), rarely or often called (cold, hot: vcc has one text section),
       for the widest vector it uses, on an alignment.  What vcc never does
       to any function: clone, merge or reorder it, merge its calls. */
    hint("minsize"),
    hint("flatten"),
    hint("cold"),
    hint("hot"),
    hint("min_vector_width"),
    hint("code_align"),
    hint("noclone"),
    hint("no_icf"),
    hint("no_reorder"),
    hint("nomerge"),
    hint("externally_visible"),
    /* vtable pointers stored though novtable says nobody reads them */
    hint("novtable"),
    /* Out of an instrumentation or hardening the driver refuses or vcc
       does not have (-fsanitize, -fsplit-stack, coverage, CFI, LTO's) */
    rule("no_sanitize", AttributeMeaning::NoSanitize, vendor, anything, "",
         "ext:gnu_attributes", true),
    hint("no_sanitize_address"),
    rule("no_sanitize_undefined", AttributeMeaning::NoSanitize, vendor,
         anything, "", "ext:gnu_attributes", true),
    hint("no_sanitize_memory"),
    hint("no_sanitize_thread"),
    hint("no_split_stack"),
    hint("no_profile_instrument_function"),
    hint("speculative_load_hardening"),
    hint("no_speculative_load_hardening"),
    hint("xray_always_instrument"),
    hint("xray_never_instrument"),
    hint("xray_log_args"),
    hint("cfi_canonical_jump_table"),
    hint("cfi_unchecked_callee"),
    hint("lto_visibility_public"),
    rule("nodebug", AttributeMeaning::NoDebug, vendor, anything, "",
         "ext:gnu_attributes", false),
    /* For a debugger, Swift's or Objective-C's importer and the static
       analyzer */
    hint("artificial"),
    hint("standalone_debug"),
    rule("preferred_name", AttributeMeaning::PreferredName, vendor, anything,
         "", "ext:clang_predefined_names", true),
    hint("preferred_type"),
    hint("swift_attr"),
    hint("swift_name"),
    hint("swift_async_name"),
    hint("swift_private"),
    hint("swift_newtype"),
    hint("swift_wrapper"),
    hint("swift_bridge"),
    hint("swift_bridged_typedef"),
    hint("swift_objc_members"),
    hint("swift_error"),
    hint("swift_async"),
    hint("swift_async_error"),
    hint("cf_returns_retained"),
    hint("cf_consumed"),
    hint("analyzer_noreturn"),
    /* (a C union's: clang ignores it in C++, "'transparent_union'
       attribute ignored") */
    hint("transparent_union"),
    /* x86-32's calling conventions, which none of vcc's targets has: "calling
       convention is not supported for this target" (ms_abi, sysv_abi,
       vectorcall, preserve_most, ... count there) */
    hint("fastcall"),
    hint("stdcall"),
    hint("thiscall"),
    hint("cdecl"),
    hint("pascal"),
    hint("regparm"),
    /* (a warning or error by the deployment target of Apple's systems) */
    hint("availability"),
    rule("suppress", AttributeMeaning::Hint, vendor | scope_bit(Namespace::Gsl),
         anything, "", "dcl.attr.grammar"),
    /* -Wdangling-gsl */
    rule("Owner", AttributeMeaning::Hint, scope_bit(Namespace::Gsl), anything,
         "", "dcl.attr.grammar"),
    rule("Pointer", AttributeMeaning::Hint, scope_bit(Namespace::Gsl), anything,
         "", "dcl.attr.grammar"),
    /* -Wthread-safety and -Wconsumed */
    hint("capability"),
    hint("reentrant_capability"),
    hint("lockable"),
    hint("scoped_lockable"),
    names_lock("acquire_capability"),
    names_lock("acquire_shared_capability"),
    names_lock("release_capability"),
    names_lock("release_shared_capability"),
    names_lock("release_generic_capability"),
    names_lock("try_acquire_capability"),
    names_lock("try_acquire_shared_capability"),
    names_lock("requires_capability"),
    names_lock("requires_shared_capability"),
    names_lock("guarded_by"),
    names_lock("pt_guarded_by"),
    names_lock("acquired_before"),
    names_lock("acquired_after"),
    names_lock("locks_excluded"),
    names_lock("assert_capability"),
    names_lock("assert_shared_capability"),
    names_lock("return_capability"),
    names_lock("lock_returned"),
    hint("no_thread_safety_analysis"),
    hint("guarded_var"),
    hint("pt_guarded_var"),
    hint("exclusive_lock_function"),
    hint("shared_lock_function"),
    hint("unlock_function"),
    hint("exclusive_trylock_function"),
    hint("shared_trylock_function"),
    hint("exclusive_locks_required"),
    hint("shared_locks_required"),
    hint("lock_returned"),
    hint("assert_exclusive_lock"),
    hint("assert_shared_lock"),
    hint("consumable"),
    hint("callable_when"),
    hint("set_typestate"),
    hint("test_typestate"),
    hint("param_typestate"),
    hint("return_typestate"),
    hint("consumable_auto_cast_state"),
    hint("consumable_set_state_on_read"),
    rule("annotate", AttributeMeaning::Annotate, vendor, anything, "",
         "ext:gnu_attributes"),
    rule("internal_linkage", AttributeMeaning::InternalLinkage, vendor,
         anything, "", "ext:gnu_attributes", true),
    rule("init_priority", AttributeMeaning::InitPriority, vendor, anything, "",
         "ext:gnu_attributes", true),
    request("no_destroy", SymbolRequest::NoDestroy),
    request("require_constant_initialization",
            SymbolRequest::ConstantInitialization),
    rule("pass_object_size", AttributeMeaning::PassObjectSize, vendor, anything,
         "", "ext:gnu_attributes", true),
    rule("pass_dynamic_object_size", AttributeMeaning::PassObjectSize, vendor,
         anything, "", "ext:gnu_attributes", true),
    rule("diagnose_if", AttributeMeaning::DiagnoseIf, vendor, function,
         "functions", "ext:clang_diagnose_if", true),
    rule("cleanup", AttributeMeaning::Cleanup, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("preserve_most", AttributeMeaning::Convention, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("preserve_all", AttributeMeaning::Convention, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("preserve_none", AttributeMeaning::Convention, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("aarch64_vector_pcs", AttributeMeaning::Convention, vendor, anything,
         "", "ext:gnu_attributes", true),
    rule("musttail", AttributeMeaning::Musttail, vendor,
         subject_bit(AttributeSubject::Statement), "return statements",
         "ext:clang_musttail"),
    /* [impl.clang]: known from Visual Studio 2022 17.3 on, whose version only
       Windows' target has; ignored on another */
    rule("constexpr", AttributeMeaning::MsConstexpr, scope_bit(Namespace::Msvc),
         function | subject_bit(AttributeSubject::Statement),
         "functions and return statements", "dcl.attr.grammar"),
    /* What the code generator or a call's rules do */
    request("noinline", SymbolRequest::Noinline),
    request("noipa", SymbolRequest::Noinline),
    request("optnone", SymbolRequest::Optnone),
    request("returns_twice", SymbolRequest::ReturnsTwice),
    request("not_tail_called", SymbolRequest::NotTailCalled),
    request("disable_tail_calls", SymbolRequest::DisableTailCalls),
    request("no_stack_protector", SymbolRequest::NoStackProtector),
    request("error", SymbolRequest::CallDiagnosed),
    request("warning", SymbolRequest::CallDiagnosed),
    request("retain", SymbolRequest::Retain),
    request("no_instrument_function", SymbolRequest::NoInstrument),
    request("uninitialized", SymbolRequest::Uninitialized),
    request("exclude_from_explicit_instantiation", SymbolRequest::Excluded),
    request("unavailable", SymbolRequest::Unavailable),
    rule("tls_model", AttributeMeaning::TlsModel, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("enable_if", AttributeMeaning::EnableIf, vendor, function, "functions",
         "ext:gnu_attributes", true),
    rule("no_specializations", AttributeMeaning::NoSpecializations, vendor,
         anything, "", "temp.expl.spec", true),
    rule("coro_return_type", AttributeMeaning::CoroutineReturnType, vendor,
         subject_bit(AttributeSubject::Class), "classes", "dcl.attr.grammar",
         true),
    rule("coro_wrapper", AttributeMeaning::CoroutineWrapper, vendor, function,
         "functions", "dcl.attr.grammar", true),
    hint("coro_lifetimebound"),
    hint("coro_disable_lifetimebound"),
    hint("coro_only_destroy_when_complete"),
    rule("trivial_abi", AttributeMeaning::TrivialAbi, vendor,
         subject_bit(AttributeSubject::Class), "classes", "ext:gnu_attributes",
         true),
    rule("dllexport", AttributeMeaning::Exported, vendor, anything, "",
         "ext:microsoft_declspec", true),
    rule("dllimport", AttributeMeaning::Imported, vendor, anything, "",
         "ext:microsoft_declspec", true),
    /* GCC's of a symbol, and mode, of the type declared */
    rule("weak", AttributeMeaning::Weak, vendor,
         function | subject_bit(AttributeSubject::Variable),
         "variables, functions, and classes", "ext:gnu_attributes", true),
    rule("weak_import", AttributeMeaning::WeakImport, vendor,
         function | subject_bit(AttributeSubject::Variable),
         "variables and functions", "ext:gnu_attributes", true),
    rule("used", AttributeMeaning::Used, vendor,
         function | subject_bit(AttributeSubject::Variable),
         "variables with non-local storage, functions, and Objective-C methods",
         "ext:gnu_attributes", true),
    rule("constructor", AttributeMeaning::Constructor, vendor, function,
         "functions", "ext:gnu_attributes", true),
    rule("destructor", AttributeMeaning::Destructor, vendor, function,
         "functions", "ext:gnu_attributes", true),
    rule("section", AttributeMeaning::Section, vendor,
         function | subject_bit(AttributeSubject::Variable),
         "functions, global variables, Objective-C methods, and Objective-C "
         "properties",
         "ext:gnu_attributes", true),
    rule("import_module", AttributeMeaning::ImportModule, vendor, function,
         "functions", "ext:clang_wasm_names", true),
    rule("import_name", AttributeMeaning::ImportName, vendor, function,
         "functions", "ext:clang_wasm_names", true),
    rule("export_name", AttributeMeaning::ExportName, vendor, function,
         "functions", "ext:clang_wasm_names", true),
    rule("alias", AttributeMeaning::Alias, vendor,
         function | subject_bit(AttributeSubject::Variable),
         "functions and global variables", "ext:gnu_attributes", true),
    rule("ifunc", AttributeMeaning::Ifunc, vendor, function, "functions",
         "ext:gnu_attributes", true),
    rule("target", AttributeMeaning::Target, vendor, function, "functions",
         "ext:gnu_attributes", true),
    rule("gnu_inline", AttributeMeaning::GnuInline, vendor, function,
         "functions", "ext:gnu_attributes", true),
    rule("nothrow", AttributeMeaning::Nothrow, vendor, function, "functions",
         "ext:gnu_attributes", true),
    rule("overloadable", AttributeMeaning::Overloadable, vendor, function,
         "functions", "ext:gnu_attributes", true),
    rule("always_inline", AttributeMeaning::AlwaysInline, vendor, function,
         "functions", "ext:gnu_attributes", true),
    rule("naked", AttributeMeaning::Naked, vendor, function, "functions",
         "ext:gnu_attributes", true),
    rule("aligned", AttributeMeaning::Aligned, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("packed", AttributeMeaning::Packed, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("ms_struct", AttributeMeaning::BitFieldUnits, vendor,
         subject_bit(AttributeSubject::Class), "structs, unions, and classes",
         "ext:gnu_attributes", true),
    rule("gcc_struct", AttributeMeaning::BitFieldUnits, vendor,
         subject_bit(AttributeSubject::Class), "structs, unions, and classes",
         "ext:gnu_attributes", true),
    rule("mode", AttributeMeaning::Mode, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("vector_size", AttributeMeaning::Vector, vendor, anything, "",
         "ext:gnu_vector_size", true),
    rule("ext_vector_type", AttributeMeaning::Vector, vendor, anything, "",
         "ext:clang_ext_vector_type", true),
    rule("neon_vector_type", AttributeMeaning::Vector, vendor, anything, "",
         "impl.clang", true),
    rule("neon_polyvector_type", AttributeMeaning::Vector, vendor, anything, "",
         "impl.clang", true),
    rule("matrix_type", AttributeMeaning::Matrix, vendor, anything, "",
         "ext:clang_matrix_type", true),
    rule("address_space", AttributeMeaning::AddressSpace, vendor, anything, "",
         "ext:clang_address_space", true),
    rule("type_visibility", AttributeMeaning::Visibility, vendor, anything, "",
         "ext:gnu_attributes", true),
});

/* [dcl.attr.grammar]/5: an attribute on what it may not apply to, as
   clang reports it: on a type or (a statement's) on a declaration
   always an error; an entity's on another entity an error, or ignored
   with a warning */
Checked misplaced(Context &context, const syntax::SyntaxAttribute &a,
                  const AttributeRule &r, const char *named,
                  AttributeSubject subject)
{
    /* (reported, and what it is written on declared without it) */
    if (subject == AttributeSubject::Type) {
        context.ill_formed(a.name, r.subclause,
                           "'{}' attribute cannot be applied to types", named);
        return done;
    }
    if (r.subjects == subject_bit(AttributeSubject::Statement)) {
        context.ill_formed(a.name, r.subclause,
                           "'{}' attribute cannot be applied to a declaration",
                           named);
        return done;
    }
    if (!r.elsewhere_ignored) {
        context.ill_formed(a.name, r.subclause,
                           "'{}' attribute only applies to {}", named,
                           r.applies_to);
        return done;
    }
    context.warning(context.location(a.name), "ignored-attributes",
                    "'{}' attribute only applies to {}", named, r.applies_to);
    return done;
}

/* [ext:gnu_attributes]: the one string-literal argument of an attribute */
Analysed<Name> string_argument(Context &context,
                               const syntax::SyntaxAttribute &a)
{
    SyntaxElement only = syntax::attribute_only_argument(a.arguments);
    if (auto text = context.string_name(only))
        return *text;
    return context.not_yet(a.name, "ext:gnu_attributes",
                           "an attribute whose argument is not one "
                           "string-literal");
}

/* [ext:gnu_attributes] no_sanitize("NAME", ...): the names have array-bounds,
   itself or in a group */
static bool excludes_bounds(Context &context, SyntaxElement arguments)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_tokens(arguments, &items);
    bool found = false;
    for (SyntaxElement item : items)
        for (const char *name :
             {"\"array-bounds\"", "\"bounds\"", "\"undefined\"", "\"all\""})
            found = found || (item.is_token() && context.spells(item, name));
    return found;
}

/* [ext:gnu_attributes] visibility("default"), "hidden", "internal" (hidden
   too, [impl.clang]) or "protected" of a function's or variable's symbol, or
   of the symbols of a class's or namespace's members; type_visibility of a
   type's own (where nothing is declared, only the default) */
Checked visibility(Context &context, const syntax::SyntaxAttribute &a,
                   AttributeSubject subject,
                   Optional<AttributeEffects &> effects)
{
    SyntaxElement only = syntax::attribute_only_argument(a.arguments);
    bool token = only && only.is_token();
    auto value = SymbolVisibility::Unsaid;
    if (token && context.spells(only, "\"default\""))
        value = SymbolVisibility::Default;
    else if (token && (context.spells(only, "\"hidden\"") ||
                       context.spells(only, "\"internal\"")))
        value = SymbolVisibility::Hidden;
    else if (token && context.spells(only, "\"protected\""))
        value = SymbolVisibility::Protected;
    bool known = subject == AttributeSubject::Declared ||
                 subject == AttributeSubject::Function ||
                 subject == AttributeSubject::Variable ||
                 subject == AttributeSubject::Class ||
                 subject == AttributeSubject::Namespace;
    if (value == SymbolVisibility::Default && (!effects || !known))
        return done;
    if (value == SymbolVisibility::Unsaid || !effects || !known)
        return context.not_yet(a.name, "ext:gnu_attributes",
                               "a visibility other than default");
    if (context.attribute_token(a).names("type_visibility"))
        effects->symbol.type_visibility = value;
    else
        effects->symbol.visibility = value;
    return done;
}

/* [ext:gnu_attributes]: argument `i` of annotate, `name` in its attribute:
   an array or a function as its pointer, any other as its value */
Checked annotation_argument(Context &context, SyntaxElement name, uint32_t i,
                            Expression argument)
{
    InitializationRules initialization(context);
    Expression value = argument;
    if (!argument.type().is_void()) {
        auto prvalue = initialization.pointer_value(argument);
        if (!prvalue)
            return prvalue.failure();
        value = *prvalue;
    }
    auto known = initialization.constant_value(value);
    if (!known)
        return known.failure();
    if (*known)
        return done;
    Failed failed = context.ill_formed(
        argument.where(), "ext:gnu_attributes",
        "'{}' attribute requires parameter {} to be a constant expression",
        context.annotation_name(name), i);
    initialization.explain_not_constant(value, value.type());
    return failed;
}

/* [ext:gnu_attributes]: annotate("note", arguments...): a note in LLVM's IR
   that vcc has none of; the string is required, and each further argument
   shall be a constant expression, one that depends on a template's
   parameters where that is instantiated */
Checked annotation(Context &context, const syntax::SyntaxAttribute &a,
                   AttributeSubject subject)
{
    const char *written = context.annotation_name(a.name);
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (a.arguments)
        syntax::attribute_argument_items(a.arguments, &items);
    if (items.empty())
        return context.ill_formed(a.name, "ext:gnu_attributes",
                                  "'{}' attribute takes at least 1 argument",
                                  written);
    if (!context.string_name(items[0]))
        return context.ill_formed(items[0], "ext:gnu_attributes",
                                  "expected string literal as argument of "
                                  "'{}' attribute",
                                  written);
    Failures failed;
    for (uint32_t i = 1; i < items.size(); i++) {
        auto analysed = ExpressionRules(context).expression(items[i]);
        if (!analysed) {
            failed.add(analysed.failure());
            continue;
        }
        if (Checked whole =
                expanded(context, *analysed, analysed->where(), "expression");
            !whole) {
            failed.add(whole.failure());
            continue;
        }
        Location at = context.location(items[i]);
        if (!analysed->is_type_dependent() && !analysed->is_value_dependent()) {
            if (Checked held =
                    annotation_argument(context, a.name, i, *analysed);
                !held)
                failed.add(held.failure());
            continue;
        }
        MemberAssertion kept{.condition = *analysed,
                             .written = SyntaxRef(a.arguments).index().index()};
        Context::StatementAssertion waits{
            .condition = kept.condition, .written = kept.written, .at = at};
        if (subject == AttributeSubject::Class)
            context.class_head_assertions.append(waits);
        else if (context.scope().kind() == ScopeKind::Class)
            context.keep_static_assert(at, kept);
        else if (context.scope().is_block()) {
            waits.written = context.kept_syntax(a.arguments).index().index();
            context.statement_assertions.append(waits);
        } else
            failed.add(context.not_yet(items[i], "ext:gnu_attributes",
                                       "a dependent argument of this "
                                       "declaration's annotate attribute"));
    }
    if (failed)
        return failed.failed();
    return done;
}

/* [ext:gnu_attributes]: an argument that is a constant (none: another) */
Optional<uint64_t> constant_argument(Context &context, SyntaxElement item)
{
    auto index = ExpressionRules(context).expression(item);
    if (!index || index->is_value_dependent())
        return none_value;
    auto value = InitializationRules(context).constant_value(*index);
    if (!value || !*value)
        return none_value;
    return (**value).low;
}

/* [ext:gnu_attributes]: the parameters nonnull(1, 3) names, its arguments
   integer constants (none: every pointer) */
uint64_t nonnull_indices(Context &context, SyntaxElement arguments)
{
    if (!arguments)
        return Function::every_pointer;
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_items(arguments, &items);
    uint64_t indices = 0;
    for (SyntaxElement item : items) {
        auto index = constant_argument(context, item);
        if (index && *index - 1 < 64)
            indices |= uint64_t{1} << (*index - 1);
    }
    if (items.empty())
        return Function::every_pointer;
    return indices;
}

/* [ext:gnu_attributes]: format(printf, M, N); -Wformat knows no other kind */
frontend::FormatPlace format_arguments(Context &context,
                                       SyntaxElement arguments)
{
    if (!arguments)
        return {};
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_items(arguments, &items);
    if (items.size() != 3)
        return {};
    bool printf_ = false;
    for (const char *name :
         {"printf", "__printf__", "gnu_printf", "__gnu_printf__"})
        printf_ = printf_ || context.spells(items[0], name);
    if (!printf_)
        return {};
    auto format = constant_argument(context, items[1]);
    auto first = constant_argument(context, items[2]);
    if (!format || !first || *format > UINT8_MAX || *first > UINT8_MAX)
        return {};
    return {.format = static_cast<uint8_t>(*format),
            .first = static_cast<uint8_t>(*first)};
}

/* [ext:gnu_attributes]: pass_object_size(TYPE), TYPE an integer
   constant 0 to 3: __builtin_object_size's second argument */
Checked object_size_parameter(Context &context,
                              const syntax::SyntaxAttribute &a,
                              AttributeEffects &effects)
{
    SourceReader::AttributeToken token = context.attribute_token(a);
    DiagnosticText named;
    named.append(token.identifier.data());
    SyntaxElement only = syntax::attribute_only_argument(a.arguments);
    if (!only)
        return context.ill_formed(a.name, "ext:gnu_attributes",
                                  "'{}' attribute takes one argument",
                                  named.text());
    Location place = context.location(only);
    auto value = ExpressionRules(context).expression(only);
    if (!value)
        return value.failure();
    if (value->is_type_dependent() || value->is_value_dependent())
        return context.not_yet(only, "ext:gnu_attributes",
                               "a dependent argument of a pass_object_size "
                               "attribute");
    InitializationRules conversion(context,
                                   {.kind = InitializedEntity::Kind::Argument,
                                    .written = {},
                                    .place = place});
    auto converted = conversion.converted_constant(
        Type::fundamental(context.size_type()), *value, "object size type");
    if (!converted)
        return converted.failure();
    uint64_t type = 4;
    if (*converted)
        type = (**converted).low;
    if (type > 3)
        return context.ill_formed(only, "ext:gnu_attributes",
                                  "'{}' attribute requires integer constant "
                                  "between 0 and 3 inclusive",
                                  named.text());
    bool dynamic = token.names("pass_dynamic_object_size");
    effects.object_size =
        Parameter::object_size_code(static_cast<uint32_t>(type), dynamic);
    return done;
}

/* [ext:gnu_attributes]: the priority of an init_priority, a constructor or
   a destructor attribute (`named`), any integral constant expression */
Analysed<uint32_t> written_priority(Context &context, SyntaxElement written,
                                    const char *named)
{
    auto value = ExpressionRules(context).expression(written);
    if (!value)
        return value.failure();
    if (value->is_type_dependent() || value->is_value_dependent())
        return context.not_yet(written, "ext:gnu_attributes",
                               "a dependent priority of an attribute");
    if (!value->type().is_integral() &&
        !value->type().is_unscoped_enumeration())
        return context.ill_formed(written, "ext:gnu_attributes",
                                  "'{}' attribute requires an integer constant",
                                  named);
    InitializationRules conversion(context,
                                   {.kind = InitializedEntity::Kind::Argument,
                                    .written = {},
                                    .place = context.location(written)});
    auto converted = conversion.converted_constant(
        Type::fundamental(FundamentalType::LongLongInt), *value, "priority");
    if (!converted)
        return converted.failure();
    if (!*converted)
        return context.ill_formed(written, "ext:gnu_attributes",
                                  "'{}' attribute requires an integer constant",
                                  named);
    auto priority = static_cast<int64_t>((**converted).low);
    if (priority < INT32_MIN || priority > UINT32_MAX)
        return context.ill_formed(
            written, "ext:gnu_attributes",
            "integer constant expression evaluates to value {} that cannot be "
            "represented in a 32-bit unsigned integer type",
            ModelInteger{.value = static_cast<uint64_t>(priority),
                         .is_signed = true});
    return static_cast<uint32_t>(priority);
}

/* [ext:gnu_attributes]: init_priority(N), 101 to 65535 (libc++'s own, in
   a system header, below) */
Checked initialization_priority(Context &context,
                                const syntax::SyntaxAttribute &a,
                                AttributeEffects &effects)
{
    SyntaxElement only = syntax::attribute_only_argument(a.arguments);
    if (!only)
        return context.not_yet(a.name, "ext:gnu_attributes",
                               "an init_priority of this argument");
    auto written = written_priority(context, only, "init_priority");
    if (!written)
        return written.failure();
    uint32_t priority = *written;
    if (priority > UINT16_MAX)
        return context.ill_formed(only, "ext:gnu_attributes",
                                  "'init_priority' attribute requires integer "
                                  "constant between 0 and 65535 inclusive");
    if (priority < 101 && !context.in_system_header(context.location(only))) {
        ModelInteger asked{.value = priority, .is_signed = false};
        return context.ill_formed(only, "ext:gnu_attributes",
                                  "requested 'init_priority' {} is reserved "
                                  "for internal use",
                                  asked);
    }
    effects.symbol.init_priority = static_cast<uint16_t>(priority);
    return done;
}

/* [ext:gnu_attributes] constructor or destructor, alone or with a
   priority ([impl.clang]: any from 65535 on, a negative one too, is as
   without one) */
Checked at_start_or_exit(Context &context, const syntax::SyntaxAttribute &a,
                         AttributeMeaning meaning, AttributeEffects &effects)
{
    SyntaxElement only = syntax::attribute_only_argument(a.arguments);
    if (only) {
        const char *named = "destructor";
        if (meaning == AttributeMeaning::Constructor)
            named = "constructor";
        auto priority = written_priority(context, only, named);
        if (!priority)
            return priority.failure();
        if (*priority < UINT16_MAX)
            effects.symbol.priority = static_cast<uint16_t>(*priority);
    }
    if (meaning == AttributeMeaning::Constructor)
        effects.symbol.before_main = true;
    else
        effects.symbol.after_main = true;
    return done;
}

/* [dcl.align]/1: alignas ( type-id ) is alignas ( alignof ( type-id ) );
   [ext:gnu_attributes] aligned without an argument: the target's largest
   alignment, 16 ([impl.clang]) */
Checked alignment(Context &context, SyntaxElement at, SyntaxElement operand,
                  SyntaxElement ellipsis, bool alignas_,
                  AttributeEffects &effects)
{
    effects.at = at;
    effects.symbol.alignas_ = effects.symbol.alignas_ || alignas_;
    uint32_t asked = 16;
    if (operand) {
        Location place = context.location(at);
        Analysed<Expression> value = [&]() -> Analysed<Expression> {
            ExpressionRules expressions(context);
            if (operand.is_token() || !TypeId::accepts(operand.kind()))
                return expressions.expression(operand);
            AliasAlignment alias;
            auto type =
                DeclarationRules(context).type_id(operand, false, alias);
            if (!type)
                return type.failure();
            if (alias.dependent)
                return context.not_yet(at, "dcl.align",
                                       "alignas of a typedef-name of a "
                                       "dependent alignment");
            return expressions.measure(place, place, true, *type, none_value,
                                       false, false, alias.bytes);
        }();
        if (!value)
            return value.failure();
        /* [temp.variadic]/5: "In an alignment-specifier ([dcl.align]); the
           pattern is the alignment-specifier without the ellipsis." */
        if (ellipsis) {
            value = ExpressionRules(context).pack_expansion(ellipsis, *value);
            if (!value)
                return value.failure();
        } else if (Checked checked =
                       expanded(context, *value, place, "expression");
                   !checked) {
            return checked.failure();
        }
        if (value->is_type_dependent() || value->is_value_dependent()) {
            add_dependent_alignment(context, effects.symbol, *value);
            return done;
        }
        auto found = alignment_value(context, place, *value, alignas_);
        if (!found)
            return found.failure();
        asked = *found;
    }
    effects.symbol.alignment = std::max(effects.symbol.alignment, asked);
    return done;
}

/* [dcl.align]/1: what an alignment-specifier may not be applied to, in
   clang's words (none: it may) */
Optional<const char *> not_aligned(AttributeSubject subject)
{
    switch (subject) {
    case AttributeSubject::Type:
        return "types";
    case AttributeSubject::Parameter:
        return "a function parameter";
    case AttributeSubject::Enumeration:
        return "an enumeration";
    default:
        return none_value;
    }
}

/* [ext:gnu_attributes] tls_model("local-exec") */
Checked thread_model(Context &context, const syntax::SyntaxAttribute &a,
                     AttributeEffects &effects)
{
    if (auto name = string_argument(context, a); !name)
        return name.failure();
    struct Named {
        const char *name;
        ThreadModel model;
    };
    static constexpr auto models = std::to_array<Named>({
        {.name = "\"global-dynamic\"", .model = ThreadModel::GlobalDynamic},
        {.name = "\"local-dynamic\"", .model = ThreadModel::LocalDynamic},
        {.name = "\"initial-exec\"", .model = ThreadModel::InitialExec},
        {.name = "\"local-exec\"", .model = ThreadModel::LocalExec},
    });
    SyntaxElement written = syntax::attribute_only_argument(a.arguments);
    ThreadModel asked = ThreadModel::Unsaid;
    for (Named model : models)
        if (context.spells(written, model.name))
            asked = model.model;
    if (asked == ThreadModel::Unsaid)
        return context.ill_formed(
            written, "ext:gnu_attributes",
            "tls_model must be \"global-dynamic\", \"local-dynamic\", "
            "\"initial-exec\" or \"local-exec\"");
    effects.symbol.tls_model = asked;
    return done;
}

/* [dcl.attr.nodiscard]/1, and GNU's older name for it */
void discard_advice(Context &context, const syntax::SyntaxAttribute &a,
                    const SourceReader::AttributeToken &token,
                    UseAdvice &advice)
{
    using enum UseAdvice::Discard;
    if (token.names("warn_unused")) {
        advice.object = true;
        return;
    }
    advice.discard = WarnUnusedResult;
    if (token.names("nodiscard"))
        advice.discard = Nodiscard;
    else if (token.scope == Namespace::Gnu && !a.gnu)
        advice.discard = GnuWarnUnusedResult;
    else if (token.scope == Namespace::Clang)
        advice.discard = ClangWarnUnusedResult;
    if (a.arguments)
        advice.discard_message =
            context.string_name(syntax::attribute_only_argument(a.arguments));
}

/* [dcl.attr.deprecated]/1: "deprecated" with or without "a string-literal";
   ([ext:gnu_attributes] clang's second one is the replacement) */
void deprecated_advice(Context &context, const syntax::SyntaxAttribute &a,
                       UseAdvice &advice)
{
    advice.deprecated = true;
    if (!a.arguments)
        return;
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_items(a.arguments, &items);
    if (!items.empty())
        advice.deprecated_message = context.string_name(items[0]);
}

/* an attribute with an effect, taken by the declaration */
Checked effect(Context &context, const syntax::SyntaxAttribute &a,
               const AttributeRule &r, AttributeEffects &effects)
{
    effects.at = a.name;
    switch (r.meaning) {
    case AttributeMeaning::Request:
        effects.symbol.requests |= static_cast<uint16_t>(r.request);
        if (r.request == SymbolRequest::Unavailable && a.arguments) {
            auto message = string_argument(context, a);
            if (!message)
                return message.failure();
            effects.symbol.unavailable_message = *message;
        }
        if (r.request == SymbolRequest::CallDiagnosed) {
            auto message = string_argument(context, a);
            if (!message)
                return message.failure();
            effects.symbol.call_message = *message;
            effects.symbol.call_warned = r.identifier == "warning";
        }
        return done;
    case AttributeMeaning::Imported:
        effects.symbol.requests |=
            static_cast<uint16_t>(SymbolRequest::Imported);
        return done;
    case AttributeMeaning::InternalLinkage:
        effects.symbol.requests |=
            static_cast<uint16_t>(SymbolRequest::InternalLinkage);
        return done;
    case AttributeMeaning::InitPriority:
        return initialization_priority(context, a, effects);
    case AttributeMeaning::PassObjectSize:
        return object_size_parameter(context, a, effects);
    case AttributeMeaning::DiagnoseIf:
        effects.add_diagnosis(a.arguments);
        return done;
    case AttributeMeaning::Cleanup: {
        SyntaxElement only = syntax::attribute_only_argument(a.arguments);
        if (!only)
            return context.ill_formed(a.name, "ext:gnu_attributes",
                                      "'cleanup' attribute takes one "
                                      "argument");
        if (effects.cleanup)
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "a second cleanup attribute");
        effects.cleanup = only;
        return done;
    }
    case AttributeMeaning::Convention: {
        if (a.arguments && syntax::attribute_only_argument(a.arguments))
            return context.ill_formed(a.name, "ext:gnu_attributes",
                                      "this attribute takes no arguments");
        CallingConvention asked = CallingConvention::PreserveMost;
        if (context.attribute_token(a).names("preserve_all"))
            asked = CallingConvention::PreserveAll;
        else if (context.attribute_token(a).names("preserve_none"))
            asked = CallingConvention::PreserveNone;
        else if (context.attribute_token(a).names("aarch64_vector_pcs"))
            asked = CallingConvention::Arm64Vector;
        if (asked == CallingConvention::Arm64Vector && !context.is_arm64()) {
            context.warning(context.location(a.name), "ignored-attributes",
                            "'aarch64_vector_pcs' calling convention is not "
                            "supported for this target");
            return done;
        }
        if (effects.convention != CallingConvention::Standard &&
            effects.convention != asked)
            return context.ill_formed(a.name, "ext:gnu_attributes",
                                      "{} and {} attributes are not compatible",
                                      convention_attribute(effects.convention),
                                      convention_attribute(asked));
        effects.convention = asked;
        return done;
    }
    case AttributeMeaning::TlsModel:
        return thread_model(context, a, effects);
    case AttributeMeaning::EnableIf:
        effects.add_condition(a.arguments);
        return done;
    case AttributeMeaning::NoSpecializations:
        effects.symbol.no_specializations = true;
        if (!a.arguments)
            return done;
        if (auto message = string_argument(context, a))
            effects.symbol.no_specializations_message = *message;
        else
            return message.failure();
        return done;
    case AttributeMeaning::Weak:
        effects.symbol.weak = true;
        return done;
    case AttributeMeaning::WeakImport:
        effects.symbol.weak_import = true;
        return done;
    case AttributeMeaning::Used:
        effects.symbol.used = true;
        return done;
    case AttributeMeaning::GnuInline:
        effects.symbol.gnu_inline = true;
        return done;
    case AttributeMeaning::AlwaysInline:
        effects.symbol.always_inline = true;
        return done;
    case AttributeMeaning::Naked:
        effects.symbol.naked = true;
        return done;
    case AttributeMeaning::Overloadable:
        effects.symbol.overloadable = true;
        return done;
    case AttributeMeaning::UsingIfExists:
        effects.if_exists = true;
        return done;
    case AttributeMeaning::AbiTag: {
        auto tag = string_argument(context, a);
        if (!tag)
            return tag.failure();
        /* ([impl.clang]: the first one written counts) */
        if (!effects.symbol.abi_tag)
            effects.symbol.abi_tag = *tag;
        return done;
    }
    case AttributeMeaning::Nothrow:
        effects.symbol.nothrow = true;
        return done;
    case AttributeMeaning::Format:
        effects.symbol.advice.format = format_arguments(context, a.arguments);
        return done;
    case AttributeMeaning::Pure:
        effects.symbol.pure = true;
        effects.symbol.advice.purity = UseAdvice::Purity::Pure;
        return done;
    case AttributeMeaning::Const:
        effects.symbol.const_ = true;
        effects.symbol.advice.purity = UseAdvice::Purity::Const;
        return done;
    case AttributeMeaning::Constructor:
    case AttributeMeaning::Destructor:
        return at_start_or_exit(context, a, r.meaning, effects);
    case AttributeMeaning::Section: {
        auto name = string_argument(context, a);
        if (!name)
            return name.failure();
        effects.symbol.section = *name;
        return done;
    }
    case AttributeMeaning::ImportModule:
    case AttributeMeaning::ImportName:
    case AttributeMeaning::ExportName: {
        if (!context.is_wasm()) {
            context.warning(context.location(a.name), "unknown-attributes",
                            "unknown attribute '{}' ignored",
                            context.name(a.name));
            return done;
        }
        auto name = string_argument(context, a);
        if (!name)
            return name.failure();
        if (r.meaning == AttributeMeaning::ImportModule)
            effects.symbol.import_module = *name;
        else if (r.meaning == AttributeMeaning::ImportName)
            effects.symbol.import_name = *name;
        else {
            effects.symbol.export_name = *name;
            effects.symbol.used = true; /* ([impl.clang]) */
        }
        return done;
    }
    case AttributeMeaning::Alias: {
        auto name = string_argument(context, a);
        if (!name)
            return name.failure();
        /* [impl.clang]: Mach-O has none (apple_layout: the target is Apple's) */
        if (context.apple_layout())
            return context.ill_formed(a.name, "ext:gnu_attributes",
                                      "aliases are not supported on darwin");
        effects.symbol.alias_of = *name;
        context.has_alias = true;
        return done;
    }
    case AttributeMeaning::Ifunc: {
        auto resolver = string_argument(context, a);
        if (!resolver)
            return resolver.failure();
        /* (a symbol of ELF's: STT_GNU_IFUNC) */
        if (context.apple_layout() || context.is_windows() || context.is_wasm())
            return context.ill_formed(a.name, "ext:gnu_attributes",
                                      "attribute 'ifunc' is not supported for "
                                      "this target");
        effects.symbol.alias_of = *resolver;
        effects.symbol.is_ifunc = true;
        context.has_alias = true;
        return done;
    }
    case AttributeMeaning::Target: {
        auto features = string_argument(context, a);
        if (!features)
            return features.failure();
        /* (target("default"): one version of several definitions) */
        if (context.spells(syntax::attribute_only_argument(a.arguments),
                           "\"default\""))
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "a function of several versions");
        effects.symbol.target = *features;
        return done;
    }
    case AttributeMeaning::TrivialAbi:
        effects.symbol.trivial_abi = true;
        context.has_trivial_abi = true;
        return done;
    case AttributeMeaning::NoUniqueAddress:
        effects.symbol.no_unique_address = true;
        return done;
    case AttributeMeaning::Packed:
        if (a.arguments)
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "a packed attribute with arguments");
        effects.symbol.packed = true;
        return done;
    case AttributeMeaning::BitFieldUnits: {
        bool same_size = context.attribute_token(a).names("ms_struct");
        BitFieldUnits asked =
            same_size ? BitFieldUnits::SameSize : BitFieldUnits::Any;
        BitFieldUnits &units = effects.symbol.bit_field_units;
        if (units != BitFieldUnits::Unsaid && units != asked)
            return context.ill_formed(
                a.name, "ext:gnu_attributes",
                "'{}' and '{}' attributes are not compatible",
                same_size ? "ms_struct" : "gcc_struct",
                same_size ? "gcc_struct" : "ms_struct");
        units = asked;
        return done;
    }
    case AttributeMeaning::Aligned: {
        SyntaxElement operand = syntax::attribute_only_argument(a.arguments);
        if (a.arguments && !operand)
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "an aligned attribute of these arguments");
        return alignment(context, a.name, operand, {}, false, effects);
    }
    case AttributeMeaning::Mode: {
        SyntaxElement mode = syntax::attribute_only_argument(a.arguments);
        if (!mode || !mode.is_identifier() || effects.mode)
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "a mode attribute without one mode name, "
                                   "or a second one");
        effects.mode = mode;
        return done;
    }
    case AttributeMeaning::Vector: {
        SyntaxElement size = syntax::attribute_only_argument(a.arguments);
        if (!size || effects.vector.at)
            return context.not_yet(a.name, "ext:gnu_vector_size",
                                   "a vector attribute without one argument, "
                                   "or a second one");
        VectorKind kind = VectorKind::Gnu;
        if (context.attribute_token(a).names("ext_vector_type"))
            kind = VectorKind::Extended;
        else if (context.attribute_token(a).names("neon_vector_type"))
            kind = VectorKind::Neon;
        else if (context.attribute_token(a).names("neon_polyvector_type"))
            kind = VectorKind::NeonPolynomial;
        effects.vector = {.at = a.name, .size = size, .kind = kind};
        return done;
    }
    case AttributeMeaning::Matrix: {
        if (effects.vector.at)
            return context.not_yet(a.name, "ext:clang_matrix_type",
                                   "a second type-making attribute");
        /* (reported, it makes no type: no size) */
        effects.vector.at = a.name;
        if (!context.matrix_enabled()) {
            Failed failed =
                context.ill_formed(a.name, "ext:clang_matrix_type",
                                   "matrix types extension is disabled. "
                                   "Pass -fenable-matrix to enable it");
            if (context.is_trapping())
                return failed;
            return done;
        }
        ScratchFrame<SyntaxElement> items(context.scratch);
        syntax::attribute_argument_items(a.arguments, &items);
        if (items.size() != 2)
            return context.ill_formed(a.name, "ext:clang_matrix_type",
                                      "'matrix_type' attribute requires "
                                      "exactly 2 arguments");
        effects.vector = {.columns = items[1], .at = a.name, .size = items[0]};
        return done;
    }
    case AttributeMeaning::AddressSpace: {
        SyntaxElement number = syntax::attribute_only_argument(a.arguments);
        if (!number)
            return context.ill_formed(a.name, r.subclause,
                                      "'address_space' attribute takes one "
                                      "argument");
        if (effects.space.at)
            return context.not_yet(a.name, r.subclause,
                                   "a second address_space attribute");
        effects.space = {.at = a.name, .number = number};
        return done;
    }
    default:
        break;
    }
    return context.not_yet(a.name, "ext:gnu_attributes",
                           "this attribute with an effect");
}

/* the integer type of 8, 16, 32, 64 or 128 bits a mode's first letter
   names (QI, HI, SI, DI, TI), None for another letter; 64 bits is long
   where it has them, as clang's int64_t */
FundamentalType integer_of_mode(const Context &context, char size,
                                bool is_signed)
{
    struct Row {
        char size;
        FundamentalType signed_, unsigned_;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.size = 'Q',
         .signed_ = FundamentalType::SignedChar,
         .unsigned_ = FundamentalType::UnsignedChar},
        {.size = 'H',
         .signed_ = FundamentalType::ShortInt,
         .unsigned_ = FundamentalType::UnsignedShortInt},
        {.size = 'S',
         .signed_ = FundamentalType::Int,
         .unsigned_ = FundamentalType::UnsignedInt},
        {.size = 'D',
         .signed_ = FundamentalType::LongInt,
         .unsigned_ = FundamentalType::UnsignedLongInt},
        {.size = 'T',
         .signed_ = FundamentalType::Int128,
         .unsigned_ = FundamentalType::UnsignedInt128},
    });
    for (Row row : rows) {
        if (row.size != size)
            continue;
        if (size == 'D' && context.width(FundamentalType::LongInt) != 64)
            row = {.size = 'D',
                   .signed_ = FundamentalType::LongLongInt,
                   .unsigned_ = FundamentalType::UnsignedLongLongInt};
        if (is_signed)
            return row.signed_;
        return row.unsigned_;
    }
    return FundamentalType::None;
}

/* the floating-point type of a mode's first letter: SF and DF, XF (x87's
   long double) and TF (binary128: long double where that is it, else
   __float128); None for another letter */
FundamentalType floating_of_mode(const Context &context, char size)
{
    if (size == 'S')
        return FundamentalType::Float;
    if (size == 'D')
        return FundamentalType::Double;
    if (size == 'X' && context.has_float128())
        return FundamentalType::LongDouble;
    if (size == 'T' && context.has_float128())
        return FundamentalType::Float128;
    if (size == 'T')
        return FundamentalType::LongDouble;
    return FundamentalType::None;
}

/* [ext:microsoft_declspec] property(get = g, put = p) */
Checked property_accessors(Context &context, const syntax::SyntaxAttribute &a,
                           AttributeEffects &effects)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_items(a.arguments, &items);
    AttributeEffects::PropertyAccessors made{
        .at = a.name, .get = {}, .put = {}};
    for (SyntaxElement item : items) {
        syntax::AssignmentParts parts;
        if (!item.is_token() && Assignment::accepts(item.kind()))
            parts = syntax::assignment_parts(Assignment(item));
        if (!parts.left || !parts.right || !parts.right.is_identifier())
            return context.ill_formed(a.name, "ext:microsoft_declspec",
                                      "expected 'get' or 'put' and an "
                                      "identifier in property declaration");
        if (context.spells(parts.left, "get") && !made.get)
            made.get = parts.right;
        else if (context.spells(parts.left, "put") && !made.put)
            made.put = parts.right;
        else
            return context.ill_formed(parts.left, "ext:microsoft_declspec",
                                      "expected 'get' or 'put' in property "
                                      "declaration, once each");
    }
    if (!made.get && !made.put)
        return context.ill_formed(a.name, "ext:microsoft_declspec",
                                  "property does not specify a getter or a "
                                  "putter");
    effects.at = a.name;
    effects.property = made;
    return done;
}

/* [ext:microsoft_uuidof]: `text`, "XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX" or
   that in braces, as the symbol of the GUID's object; none: malformed */
Optional<Name> guid_name(Context &context, std::string_view text)
{
    static constexpr std::string_view form =
        "XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX";
    if (text.size() == form.size() + 2 && text.front() == '{' &&
        text.back() == '}')
        text = text.substr(1, form.size());
    if (text.size() != form.size())
        return none_value;
    std::array<char, form.size() + sizeof "_GUID_"> name{"_GUID_"};
    for (size_t i = 0; i < form.size(); i++) {
        char c = text[i];
        bool upper = c >= 'A' && c <= 'F';
        bool digit = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || upper;
        if (digit != (form[i] == 'X') || (!digit && c != '-'))
            return none_value;
        if (upper)
            c = static_cast<char>(c - 'A' + 'a');
        if (!digit)
            c = '_';
        name[strlen("_GUID_") + i] = c;
    }
    return context.name_of(name.data());
}

/* [ext:microsoft_declspec] uuid("..."): of a class or enumeration */
Checked uuid(Context &context, const syntax::SyntaxAttribute &a,
             AttributeSubject subject, Optional<AttributeEffects &> effects)
{
    if (!effects || effects->sizes_only ||
        (subject != AttributeSubject::Class &&
         subject != AttributeSubject::Enumeration))
        return done;
    auto text =
        context.string_name(syntax::attribute_only_argument(a.arguments));
    if (!text)
        return context.ill_formed(a.name, "ext:microsoft_declspec",
                                  "expected string literal as argument of "
                                  "'uuid' attribute");
    size_t length = 0;
    const char *spelled = context.spelling(*text, &length);
    auto name = guid_name(context, {spelled, length});
    if (!name)
        return context.ill_formed(a.name, "ext:microsoft_declspec",
                                  "uuid attribute contains a malformed GUID");
    if (effects->symbol.guid && !(*effects->symbol.guid == *name))
        return context.ill_formed(a.name, "ext:microsoft_declspec",
                                  "uuid does not match previous declaration");
    effects->at = a.name;
    effects->symbol.guid = *name;
    return done;
}

/* [ext:microsoft_declspec]: the names __declspec takes that have no
   __attribute__ of their own; true in `taken`: the attribute is dealt with */
Checked microsoft_attribute(Context &context, const syntax::SyntaxAttribute &a,
                            const SourceReader::AttributeToken &token,
                            AttributeSubject subject,
                            Optional<AttributeEffects &> effects, bool &taken)
{
    taken = true;
    bool here = effects && !effects->sizes_only;
    if (token.names("align")) {
        SyntaxElement operand = syntax::attribute_only_argument(a.arguments);
        if (here && operand)
            return alignment(context, a.name, operand, {}, false, *effects);
        return context.not_yet(a.name, "ext:microsoft_declspec",
                               "__declspec(align) here");
    }
    if (token.names("property")) {
        if (here)
            return property_accessors(context, a, *effects);
        return context.not_yet(a.name, "ext:microsoft_declspec",
                               "__declspec(property) here");
    }
    if (token.names("thread")) {
        if (!here)
            return context.not_yet(a.name, "ext:microsoft_declspec",
                                   "__declspec(thread) here");
        effects->at = a.name;
        effects->thread = a.name;
        return done;
    }
    if (token.names("selectany")) {
        if (!here)
            return context.not_yet(a.name, "ext:microsoft_declspec",
                                   "__declspec(selectany) here");
        effects->at = a.name;
        effects->symbol.selectany = true;
        return done;
    }
    if (token.names("uuid"))
        return uuid(context, a, subject, effects);
    /* they change nothing generated */
    if (token.names("safebuffers") || token.names("jitintrinsic") ||
        token.names("no_init_all") || token.names("spectre") ||
        token.names("appdomain") || token.names("process"))
        return done;
    /* of the Microsoft layout and its sections alone */
    if (token.names("empty_bases") && context.microsoft_layout() && here &&
        subject == AttributeSubject::Class) {
        effects->symbol.empty_bases = true;
        return done;
    }
    bool layout = token.names("empty_bases") || token.names("layout_version") ||
                  token.names("code_seg");
    if (layout && !context.is_windows())
        return done;
    /* [impl.clang]: a class's __declspec(nothrow) is ignored */
    if (token.names("nothrow") && subject == AttributeSubject::Class) {
        context.warning(context.location(a.name), "ignored-attributes",
                        "'nothrow' attribute only applies to functions");
        return done;
    }
    /* those __attribute__ spells too */
    if (token.names("allocator") || token.names("deprecated") ||
        token.names("dllexport") || token.names("dllimport") ||
        token.names("no_sanitize_address") || token.names("noalias") ||
        token.names("naked") || token.names("noinline") ||
        token.names("noreturn") || token.names("nothrow") ||
        token.names("novtable") || token.names("restrict")) {
        taken = false;
        return done;
    }
    if (layout || token.names("cpu_dispatch") || token.names("cpu_specific")) {
        DiagnosticText what;
        context.format(what, "__declspec({})", context.name(a.name));
        return context.not_yet(a.name, "ext:microsoft_declspec", what.text());
    }
    /* [impl.clang] */
    context.warning(context.location(a.name), "ignored-attributes",
                    "__declspec attribute '{}' is not supported",
                    context.name(a.name));
    return done;
}

/* [ext:microsoft_calling_convention]: `a` is __ptr32, where a pointer can be
   of 4 bytes */
static bool narrows_pointer(Context &context, const syntax::SyntaxAttribute &a)
{
    return !a.other && context.has_narrow_pointers() &&
           context.spells(a.name, "__ptr32");
}

/* [ext:gnu_attributes]: what is asked of a function or variable, never of a
   type */
static bool is_of_declaration(AttributeMeaning meaning)
{
    switch (meaning) {
    case AttributeMeaning::Weak:
    case AttributeMeaning::WeakImport:
    case AttributeMeaning::Used:
    case AttributeMeaning::Request:
    case AttributeMeaning::TlsModel:
    case AttributeMeaning::Constructor:
    case AttributeMeaning::Destructor:
    case AttributeMeaning::Section:
    case AttributeMeaning::ImportModule:
    case AttributeMeaning::ImportName:
    case AttributeMeaning::ExportName:
    case AttributeMeaning::Alias:
    case AttributeMeaning::Ifunc:
    case AttributeMeaning::Visibility:
    case AttributeMeaning::GnuInline:
    case AttributeMeaning::Nothrow:
    case AttributeMeaning::Pure:
    case AttributeMeaning::Const:
    case AttributeMeaning::AlwaysInline:
    case AttributeMeaning::Naked:
    case AttributeMeaning::Aligned:
    case AttributeMeaning::Packed:
    case AttributeMeaning::InitPriority:
    case AttributeMeaning::InternalLinkage:
        return true;
    default:
        return false;
    }
}

Checked attribute(Context &context, const syntax::SyntaxAttribute &a,
                  AttributeSubject subject,
                  Optional<AttributeEffects &> effects)
{
    if (a.other) {
        if (Optional<const char *> refused = not_aligned(subject))
            return context.ill_formed(a.other, "dcl.align",
                                      "'alignas' attribute cannot be applied "
                                      "to {}",
                                      *refused);
        if (!effects || !AlignmentSpecifier::accepts(a.other.kind()))
            return context.not_yet(a.other, "dcl.align",
                                   "an alignment-specifier");
        return alignment(context, a.other, syntax::alignment_operand(a.other),
                         syntax::alignment_ellipsis(a.other), true, *effects);
    }
    /* (the parser keeps a calling convention in a declarator as a GNU
       specifier of its own) */
    if (is_convention_or_nullability(a.name)) {
        /* (a parameter's are asked for again, once its pointer has taken
           it) */
        if (effects && narrows_pointer(context, a) &&
            (effects->narrow ||
             (subject == AttributeSubject::Type && effects->sizes_only))) {
            effects->narrow = true;
            return done;
        }
        auto convention = calling_convention(context, a.name);
        if (!convention)
            return convention.failure();
        if (*convention)
            return done;
    }
    SourceReader::AttributeToken token = context.attribute_token(a);
    if (a.declspec) {
        bool taken = false;
        if (Checked checked =
                microsoft_attribute(context, a, token, subject, effects, taken);
            !checked || taken)
            return checked;
    }
    auto found = attribute_rule(context, a);
    if (effects && subject != AttributeSubject::Parameter)
        ThreadSafetyRules(context).declared(a, token, *effects);
    DiagnosticText named;
    named.append(token.identifier.data());
    if (!found) {
        /* [ext:gnu_attributes] MSVC's spellings of how the calls of a
           statement are inlined, an optimization vcc does not take */
        if (subject == AttributeSubject::Statement &&
            (token.names("noinline") || token.names("forceinline")))
            return done;
        DiagnosticText what;
        context.format(what, "the attribute '{}'", named.text());
        return context.not_yet(a.name, "dcl.attr.grammar", what.text());
    }
    const AttributeRule &r = *found;
    /* [ext:gnu_attributes] ([impl.clang]): `int *__attribute__((weak)) p`
       asks it of p; [[gnu::weak]] there is of the pointer */
    bool passed = effects && effects->passes_declared && a.gnu &&
                  is_of_declaration(r.meaning);
    if (passed)
        subject = AttributeSubject::Declared;
    /* (a ptr-operator's: a parameter's pass_object_size alone; those a
       lambda-expression's operator() takes) */
    bool taken =
        effects &&
        (!effects->sizes_only || passed ||
         r.meaning == AttributeMeaning::PassObjectSize ||
         r.meaning == AttributeMeaning::Cleanup ||
         r.meaning == AttributeMeaning::DiagnoseIf ||
         r.meaning == AttributeMeaning::AddressSpace ||
         (r.meaning == AttributeMeaning::Discard && effects->of_lambda) ||
         (r.meaning == AttributeMeaning::Target &&
          (effects->passes_declared || effects->of_lambda)));
    /* [dcl.attr.grammar]/5: "If an attribute-specifier-seq that
       appertains to some entity or statement contains an attribute ...
       that is not allowed to apply to that entity or statement, the
       program is ill-formed" (an implementation's: ignored with a
       warning, as clang) */
    bool statement_only =
        r.subjects == subject_bit(AttributeSubject::Statement);
    bool decided = subject != AttributeSubject::Declared;
    if (token.scope == Namespace::None &&
        ((decided && !(r.subjects & subject_bit(subject))) ||
         (!decided && statement_only)))
        return misplaced(context, a, r, named.text(), subject);
    switch (r.meaning) {
    /* (fallthrough: a statement's, ill-formed on anything else by its
       subjects) */
    case AttributeMeaning::Hint:
        if (effects && token.names("nonnull"))
            effects->nonnull |= nonnull_indices(context, a.arguments);
        if (effects && token.names("noreturn") &&
            token.scope != Namespace::None)
            effects->vendor_noreturn = effects->symbol.advice.noreturn = true;
        if (effects && token.names("alloc_align") && a.arguments)
            effects->alignments |= nonnull_indices(context, a.arguments);
        if (effects && (token.names("maybe_unused") || token.names("unused")))
            effects->symbol.advice.maybe_unused = true;
        if (effects && token.names("lifetimebound"))
            effects->lifetimebound = true;
        return done;
    case AttributeMeaning::Likely:
    case AttributeMeaning::Unlikely:
    case AttributeMeaning::Fallthrough:
        return done;
    case AttributeMeaning::MayAlias:
        context.may_alias.append(context.location(a.name));
        return done;
    case AttributeMeaning::PreferredName:
        if (effects)
            effects->add_preferred(a.arguments);
        return done;
    /* (a parameter's may name those before it, [basic.scope.param]) */
    case AttributeMeaning::NamesLock:
        if (subject == AttributeSubject::Parameter && a.arguments)
            return lock_names(context, a.arguments);
        /* ([impl.clang]: the others of a pointer to function may name its
           parameters, which no scope has here: not looked up) */
        if (effects && a.arguments) {
            effects->locks = a.arguments;
            effects->returns_lock = token.names("lock_returned") ||
                                    token.names("return_capability");
        }
        return done;
    case AttributeMeaning::CoroutineReturnType:
        if (effects)
            effects->symbol.coroutine_return_type = true;
        return done;
    case AttributeMeaning::CoroutineWrapper:
        if (effects)
            effects->symbol.coroutine_wrapper = true;
        return done;
    /* (a statement's: attributed-statement.cpp) */
    case AttributeMeaning::Musttail:
    case AttributeMeaning::Assume:
        if (subject == AttributeSubject::Statement)
            return done;
        return misplaced(context, a, r, named.text(), subject);
    case AttributeMeaning::MsConstexpr:
        if (subject != AttributeSubject::Function &&
            subject != AttributeSubject::Declared &&
            subject != AttributeSubject::Statement)
            return context.ill_formed(a.name, r.subclause,
                                      "'msvc::constexpr' attribute only "
                                      "applies to {}",
                                      r.applies_to);
        /* (a call of one in a constant expression is refused as any
           function's that is not constexpr) */
        if (effects)
            effects->microsoft_constexpr = a.name;
        return done;
    case AttributeMeaning::Visibility:
        return visibility(context, a, subject, effects);
    /* (of what sema has no check of, nothing) */
    case AttributeMeaning::NoSanitize:
        /* (no_sanitize_undefined has none) */
        if (taken && (!a.arguments || excludes_bounds(context, a.arguments)))
            effects->symbol.unchecked_bounds = true;
        return done;
    case AttributeMeaning::NoDebug:
        if (taken)
            effects->symbol.no_debug.asked = true;
        return done;
    case AttributeMeaning::Discard:
        if (taken)
            discard_advice(context, a, token, effects->symbol.advice);
        return done;
    case AttributeMeaning::Deprecated:
        context.deprecated_place.deprecated = true;
        if (taken)
            deprecated_advice(context, a, effects->symbol.advice);
        return done;
    case AttributeMeaning::Annotate:
        return annotation(context, a, subject);
    case AttributeMeaning::InternalLinkage:
        if (a.arguments && syntax::attribute_only_argument(a.arguments))
            return context.ill_formed(a.name, r.subclause,
                                      "'internal_linkage' attribute takes no "
                                      "arguments");
        /* (clang: a warning, the attribute ignored) */
        if (subject == AttributeSubject::Enumeration ||
            subject == AttributeSubject::Namespace) {
            context.warning(context.location(a.name), "ignored-attributes",
                            "'internal_linkage' attribute only applies to "
                            "variables, functions, and classes");
            return done;
        }
        if (subject == AttributeSubject::Class)
            return context.not_yet(a.name, r.subclause,
                                   "a class of internal linkage");
        if (taken)
            return effect(context, a, r, *effects);
        break;
    /* "'dllimport' attribute is not supported on this target": Windows' */
    case AttributeMeaning::Exported:
        if (!context.is_windows())
            return done;
        break;
    case AttributeMeaning::Imported:
        /* [impl.clang]: on another target the attribute is ignored, but a
           variable declared with it and no initializer is not defined */
        if (!context.is_windows()) {
            if (effects)
                effects->symbol.requests |=
                    static_cast<uint16_t>(SymbolRequest::Imported);
            return done;
        }
        if (taken)
            return effect(context, a, r, *effects);
        break;
    case AttributeMeaning::VtableSigning:
        if (effects && subject == AttributeSubject::Class) {
            effects->signs_vtable_again =
                static_cast<bool>(effects->symbol.signs_vtable);
            effects->symbol.signs_vtable = context.location(a.name);
        }
        return vtable_signing(context, a);
    case AttributeMeaning::TrivialAbi:
    case AttributeMeaning::BitFieldUnits:
        if (effects)
            return effect(context, a, r, *effects);
        break;
    /* [impl.clang]: "unknown attribute 'no_unique_address' ignored" with
       Microsoft's layout, whose own is msvc::no_unique_address */
    case AttributeMeaning::NoUniqueAddress:
        if (context.microsoft_layout() == (r.scopes == standard))
            return done;
        if (taken)
            return effect(context, a, r, *effects);
        break;
    case AttributeMeaning::Weak:
    case AttributeMeaning::WeakImport:
    case AttributeMeaning::Used:
    case AttributeMeaning::Request:
    case AttributeMeaning::TlsModel:
    case AttributeMeaning::NoSpecializations:
    case AttributeMeaning::EnableIf:
    case AttributeMeaning::Constructor:
    case AttributeMeaning::Destructor:
    case AttributeMeaning::Section:
    case AttributeMeaning::ImportModule:
    case AttributeMeaning::ImportName:
    case AttributeMeaning::ExportName:
    case AttributeMeaning::Alias:
    case AttributeMeaning::Ifunc:
    case AttributeMeaning::Target:
    case AttributeMeaning::GnuInline:
    case AttributeMeaning::Nothrow:
    case AttributeMeaning::Format:
    case AttributeMeaning::Pure:
    case AttributeMeaning::Const:
    case AttributeMeaning::Overloadable:
    case AttributeMeaning::AlwaysInline:
    case AttributeMeaning::Naked:
    case AttributeMeaning::Aligned:
    case AttributeMeaning::Packed:
    case AttributeMeaning::Mode:
    case AttributeMeaning::Vector:
    case AttributeMeaning::Matrix:
    case AttributeMeaning::AddressSpace:
    case AttributeMeaning::InitPriority:
    case AttributeMeaning::PassObjectSize:
    case AttributeMeaning::DiagnoseIf:
    case AttributeMeaning::Cleanup:
    case AttributeMeaning::Convention:
        if (taken)
            return effect(context, a, r, *effects);
        /* (it changes nothing where a function is not declared) */
        if (r.meaning == AttributeMeaning::AlwaysInline ||
            r.meaning == AttributeMeaning::Pure ||
            r.meaning == AttributeMeaning::Format ||
            r.meaning == AttributeMeaning::Const ||
            r.request == SymbolRequest::Noinline)
            return done;
        break;
    /* [abi:mangle.abi-tag]: a namespace's tag is not written in its
       members' names (the namespace's name is), but is one of the tags of
       their types */
    case AttributeMeaning::UsingIfExists:
        if (effects && effects->of_using_declarator)
            return effect(context, a, r, *effects);
        return misplaced(context, a, r, named.text(), subject);
    case AttributeMeaning::AbiTag:
        if (taken)
            return effect(context, a, r, *effects);
        break;
    case AttributeMeaning::NotAnalysed:
        break;
    }
    DiagnosticText what;
    context.format(what, "the attribute '{}'", named.text());
    return context.not_yet(a.name, r.subclause, what.text());
}

/* each attribute in turn, after a failure too; the first refusal is the
   list's failure, else the first error */
struct EachAttribute {
    Context &context;
    AttributeSubject subject = AttributeSubject::Declared;
    Optional<AttributeEffects &> effects;
    Failures failed;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        failed.add(attribute(context, a, subject, effects));
    }
};

struct FindOfFunction {
    Context &context;
    FunctionAttributes found{};

    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (a.other)
            return;
        SourceReader::AttributeToken token = context.attribute_token(a);
        if (token.names("nonnull"))
            found.nonnull |= nonnull_indices(context, a.arguments);
        if (token.names("alloc_align") && a.arguments)
            found.alignments |= nonnull_indices(context, a.arguments);
        if (!token.names("noreturn"))
            return;
        if (token.scope == Namespace::None)
            found.noreturn = true;
        else
            found.vendor_noreturn = true;
    }
};

bool makes_type(const AttributeRule &rule)
{
    return rule.meaning == AttributeMeaning::Vector ||
           rule.meaning == AttributeMeaning::Matrix ||
           rule.meaning == AttributeMeaning::AddressSpace;
}

struct FindThread {
    Context &context;
    SyntaxElement found{};

    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (a.declspec && !a.other &&
            context.attribute_token(a).names("thread"))
            found = a.name;
    }
};

struct FindMadeType {
    Context &context;
    bool found = false;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        auto rule = attribute_rule(context, a);
        found =
            found || (rule && makes_type(*rule)) || narrows_pointer(context, a);
    }
};

struct TakeMadeType {
    Context &context;
    AttributeEffects &effects;
    Failures failed;
    FindThread thread;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        thread(a);
        auto rule = attribute_rule(context, a);
        if (rule && makes_type(*rule))
            failed.add(effect(context, a, *rule, effects));
    }
};

} // namespace

bool makes_type(Context &context, SyntaxElement seq)
{
    FindMadeType find{.context = context};
    syntax::each_attribute(seq, find);
    return find.found;
}

Checked type_making_attributes(Context &context, SyntaxElement seq,
                               AttributeEffects &effects,
                               Optional<SyntaxElement &> thread)
{
    TakeMadeType take{.context = context,
                      .effects = effects,
                      .failed = {},
                      .thread = {.context = context}};
    syntax::each_attribute(seq, take);
    if (thread)
        *thread = take.thread.found;
    if (take.failed)
        return take.failed.failed();
    return done;
}

FunctionAttributes function_attributes(Context &context, SyntaxElement seq)
{
    FindOfFunction find{.context = context};
    syntax::each_attribute(seq, find);
    return find.found;
}

Optional<const AttributeRule &> attribute_rule(Context &context,
                                               const syntax::SyntaxAttribute &a)
{
    if (a.other)
        return none_value;
    SourceReader::AttributeToken token = context.attribute_token(a);
    for (const AttributeRule &r : rules)
        if ((r.scopes & scope_bit(token.scope)) && token.names(r.identifier))
            return r;
    return none_value;
}

Checked instantiated_annotation(Context &context, SyntaxElement written,
                                Expression argument, Location at)
{
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_items(written, &items);
    for (uint32_t i = 1; i < items.size(); i++)
        if (context.location(items[i]) == at)
            return annotation_argument(
                context, syntax::gnu_attribute_name(written), i, argument);
    return done;
}

Checked lock_names(Context &context, SyntaxElement arguments)
{
    Deeper operand_of(context.within.unevaluated);
    ScratchFrame<SyntaxElement> items(context.scratch);
    syntax::attribute_argument_items(arguments, &items);
    Failures failures;
    for (SyntaxElement item : items)
        failures.add(ExpressionRules(context).expression(item));
    if (failures)
        return failures.failed();
    return done;
}

void add_dependent_alignment(Context &context, SymbolAttributes &asked,
                             Expression value)
{
    if (!asked.dependent_alignment) {
        asked.dependent_alignment = value.index();
        return;
    }
    Expression before = context.expression(*asked.dependent_alignment);
    ScratchFrame<Expression> values(context.scratch);
    if (before.kind() == ExpressionKind::BracedList) {
        for (Expression one : before.arguments())
            values.append(one);
    } else {
        values.append(before);
    }
    values.append(value);
    asked.dependent_alignment =
        Expression(new (context) BracedListNode(value.where(), values)).index();
}

Analysed<uint32_t> alignment_value(Context &context, Location at,
                                   Expression asked, bool alignas_)
{
    InitializationRules conversion(context,
                                   {.kind = InitializedEntity::Kind::Argument,
                                    .written = {},
                                    .place = at});
    auto value = conversion.converted_constant(
        Type::fundamental(context.size_type()), asked, "requested alignment");
    if (!value)
        return value.failure();
    if (!*value)
        return context.ill_formed(at, "dcl.align",
                                  "'aligned' attribute requires integer "
                                  "constant");
    uint64_t bytes = (**value).low;
    if (!bytes && alignas_)
        return 0;
    if (!std::has_single_bit(bytes))
        return context.ill_formed(at, "dcl.align",
                                  "requested alignment is not a power of 2");
    /* /2: "if the constant expression does not evaluate to an alignment
       value ... that is supported by the implementation": clang's ELF limit */
    if (bytes > uint64_t{1} << 32)
        return context.ill_formed(at, "dcl.align",
                                  "requested alignment must be 4294967296 "
                                  "bytes or smaller");
    if (bytes > uint64_t{1} << 31)
        return context.not_yet(at, "dcl.align", "an alignment this large");
    return static_cast<uint32_t>(bytes);
}

Checked strict_enough(Context &context, Location at,
                      const SymbolAttributes &asked, Type type)
{
    if (!asked.alignas_ || !asked.alignment || type.is_dependent())
        return done;
    type = type.without_reference();
    auto natural = context.layout(type);
    if (!natural || asked.alignment >= natural->alignment)
        return done;
    return context.ill_formed(at, "dcl.align",
                              "requested alignment is less than minimum "
                              "alignment of {} for type '{}'",
                              ModelInteger{.value = natural->alignment}, type);
}

Checked no_effects(Context &context, const AttributeEffects &effects)
{
    if (!effects.at)
        return done;
    /* (reported, and what it is written on declared without it) */
    if (effects.symbol.no_unique_address) {
        context.ill_formed(effects.at, "dcl.attr.nouniqueaddr",
                           "'no_unique_address' attribute only applies "
                           "to non-bit-field non-static data members");
        return done;
    }
    return context.not_yet(effects.at, "ext:gnu_attributes",
                           "this attribute of this declaration");
}

Checked gnu_declarator(Context &context, SyntaxElement written,
                       AttributeEffects &effects)
{
    if (!written)
        return done;
    if (SyntaxElement label = syntax::gnu_asm_label(written)) {
        auto name = context.string_name(syntax::asm_label_name(label));
        if (!name)
            return context.not_yet(label, "ext:gnu_asm_label",
                                   "an asm label of these characters");
        effects.symbol.asm_label = *name;
        effects.at = label;
    }
    ScratchFrame<SyntaxElement> specifiers(context.scratch);
    syntax::gnu_attribute_specifiers(written, &specifiers);
    for (SyntaxElement e : specifiers)
        if (Checked checked =
                attributes(context, e, AttributeSubject::Declared, effects);
            !checked)
            return checked;
    return done;
}

/* [ext:gnu_attributes] mode (GCC manual, Common Variable Attributes): "the
   data type for the declaration", "whichever type corresponds to the mode":
   an integer type of the mode's width that keeps its signedness, a
   floating-point type, or a complex type of one */
Analysed<Type> type_of_mode(Context &context, SyntaxElement mode, Type type)
{
    struct Named {
        const char *name;
        char size;
        /* I, F or C; P: an integer of a pointer's width */
        char form;
    };
    static constexpr auto modes = std::to_array<Named>({
        {.name = "QI", .size = 'Q', .form = 'I'},
        {.name = "HI", .size = 'H', .form = 'I'},
        {.name = "SI", .size = 'S', .form = 'I'},
        {.name = "DI", .size = 'D', .form = 'I'},
        {.name = "TI", .size = 'T', .form = 'I'},
        {.name = "byte", .size = 'Q', .form = 'I'},
        {.name = "word", .size = 'D', .form = 'P'},
        {.name = "pointer", .size = 'D', .form = 'P'},
        {.name = "unwind_word", .size = 'D', .form = 'P'},
        {.name = "SF", .size = 'S', .form = 'F'},
        {.name = "DF", .size = 'D', .form = 'F'},
        {.name = "XF", .size = 'X', .form = 'F'},
        {.name = "TF", .size = 'T', .form = 'F'},
        {.name = "SC", .size = 'S', .form = 'C'},
        {.name = "DC", .size = 'D', .form = 'C'},
        {.name = "XC", .size = 'X', .form = 'C'},
        {.name = "TC", .size = 'T', .form = 'C'},
    });
    SourceReader::AttributeToken written =
        context.attribute_token({.name = mode});
    CvQualifiers cv;
    if (!type.as_array())
        cv = type.qualifiers();
    for (Named m : modes) {
        if (!written.names(m.name))
            continue;
        FundamentalType of = FundamentalType::None;
        if (m.form == 'I' || m.form == 'P') {
            char size = m.size;
            if (m.form == 'P' && context.pointer_layout().size == 4)
                size = 'S';
            if (type.is_integral() &&
                type.fundamental_type() != FundamentalType::Bool)
                of = integer_of_mode(
                    context, size, context.is_signed(type.fundamental_type()));
        } else if ((m.form == 'F' && type.is_floating_point()) ||
                   (m.form == 'C' && type.as_complex())) {
            of = floating_of_mode(context, m.size);
        }
        if (of == FundamentalType::None)
            break;
        Type made = Type::fundamental(of);
        if (m.form == 'C')
            made = context.complex_of(made);
        return made.qualified(cv);
    }
    return context.not_yet(mode, "ext:gnu_attributes",
                           "this mode of a declaration of this type");
}

Checked attributes(Context &context, SyntaxElement seq,
                   AttributeSubject subject,
                   Optional<AttributeEffects &> effects)
{
    EachAttribute each{.context = context,
                       .subject = subject,
                       .effects = effects,
                       .failed = {}};
    syntax::each_attribute(seq, each);
    if (!each.failed)
        return done;
    /* (an attribute reported is no attribute: what it is written on is
       analysed without it) */
    Failed failed = each.failed.failed();
    if (failed.why == Failure::Diagnosed && !context.is_trapping())
        return done;
    return failed;
}

Checked same_abi_tag(Context &context, Declaration declared,
                     const SymbolAttributes &asked, Location at)
{
    if (!asked.abi_tag || declared.where() == at)
        return done;
    Optional<Name> first = declared.abi_tag();
    if (!first)
        return context.ill_formed(at, "abi:mangle.abi-tag",
                                  "cannot add 'abi_tag' attribute in a "
                                  "redeclaration");
    if (!(*first == *asked.abi_tag))
        return context.ill_formed(at, "abi:mangle.abi-tag",
                                  "'abi_tag' {} missing in original "
                                  "declaration",
                                  *asked.abi_tag);
    return done;
}

Checked same_import(Context &context, Declaration declared,
                    const SymbolAttributes &asked, Location at)
{
    SymbolAttributes earlier = declared.symbol_attributes();
    bool imported = earlier.asks(SymbolRequest::Imported);
    if (!context.is_windows() || declared.where() == at ||
        asked.asks(SymbolRequest::Imported) == imported)
        return done;
    auto f = declared.as_function();
    /* (an explicit specialization says it for itself) */
    if (f && f->specialization())
        return done;
    if (!imported) {
        /* (a builtin's first declaration is the compiler's) */
        if (f && f->builtin_descriptor())
            return done;
        Failed failed = context.ill_formed(at, "ext:microsoft_declspec",
                                           "redeclaration of '{}' cannot add "
                                           "'dllimport' attribute",
                                           declared.name());
        context.note(declared.where(), "previous declaration is here");
        return failed;
    }
    /* (clang's words; for cl.exe a warning, and it defines nothing) */
    if (declared.as_variable() && declared.scope().kind() == ScopeKind::Class) {
        Failed failed = context.ill_formed(at, "ext:microsoft_declspec",
                                           "definition of dllimport static "
                                           "field not allowed");
        context.note(declared.where(), "attribute is here");
        return failed;
    }
    /* ([impl.clang]: an inline definition is for the calls here) */
    if (f && f->is_inline())
        return done;
    context.warning(at, "inconsistent-dllimport",
                    "'{}' redeclared without 'dllimport' attribute: previous "
                    "'dllimport' ignored",
                    declared.name());
    earlier.take_back(SymbolRequest::Imported);
    context.set_symbol_attributes(declared, earlier);
    return done;
}

Checked same_guid(Context &context, Declaration declared,
                  const SymbolAttributes &asked, Location at)
{
    Optional<Name> earlier = declared.symbol_attributes().guid;
    if (!asked.guid || !earlier || *earlier == *asked.guid)
        return done;
    Failed failed =
        context.ill_formed(at, "ext:microsoft_declspec",
                           "uuid does not match previous declaration");
    context.note(declared.where(), "previous declaration is here");
    return failed;
}

Checked same_asm_label(Context &context, Declaration declared,
                       const SymbolAttributes &asked, Location at)
{
    if (!asked.asm_label || declared.where() == at)
        return done;
    Optional<Name> earlier = declared.symbol_attributes().asm_label;
    if (!earlier || *earlier == *asked.asm_label)
        return done;
    Failed failed =
        context.ill_formed(at, "ext:gnu_asm_labels", "conflicting asm label");
    context.note(declared.where(), "previous declaration is here");
    return failed;
}

} // namespace cplusplus::sema

} // extern "C++"
