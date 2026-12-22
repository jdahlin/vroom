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
#include "attributes.h"

#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "declarations.h"

#include <bit>
#include <algorithm>

namespace cplusplus::sema2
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

constexpr uint8_t standard = scope_bit(Namespace::None);
constexpr uint8_t vendor =
    scope_bit(Namespace::Gnu) | scope_bit(Namespace::Clang);
constexpr uint16_t anything = 0xffff;
constexpr uint16_t function = subject_bit(AttributeSubject::Function);
/* [dcl.attr.deprecated]/2, [dcl.attr.unused]/2: "a class, a typedef-name,
   a variable, a non-static data member, a function, ..., an enumeration"
   (a parameter is a variable) */
constexpr uint16_t declared_entities =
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

constexpr auto rules = std::to_array<AttributeRule>({
    /* [dcl.attr.depend]/1, [dcl.attr.deprecated]/1, [dcl.attr.unused]/1,
       [dcl.attr.nodiscard]/1, [dcl.attr.noreturn]/1: each a diagnostic or
       a promise; P2156R1's "at most once in each attribute-list", removed
       in C++23 and by implementations in every edition, is not checked */
    rule("carries_dependency", AttributeMeaning::Hint, standard,
         function | subject_bit(AttributeSubject::Parameter),
         "parameters, Objective-C methods, and functions", "dcl.attr.depend"),
    rule("deprecated", AttributeMeaning::Hint, standard | vendor,
         declared_entities | subject_bit(AttributeSubject::Namespace),
         "variables, functions, classes, enums, and namespaces",
         "dcl.attr.deprecated", true),
    rule("maybe_unused", AttributeMeaning::Hint, standard, declared_entities,
         "variables, value declarations, non-static data members, types, "
         "enums, enumerators, labels, non-static data members, Objective-C "
         "methods, functions, and function pointers",
         "dcl.attr.unused", true),
    rule("nodiscard", AttributeMeaning::Hint, standard,
         function | subject_bit(AttributeSubject::Class) |
             subject_bit(AttributeSubject::Enumeration),
         "Objective-C methods, enums, structs, unions, classes, functions, "
         "function pointers, and typedefs",
         "dcl.attr.nodiscard", true),
    rule("noreturn", AttributeMeaning::Hint, standard | vendor, function,
         "functions", "dcl.attr.noreturn"),
    /* [dcl.attr.nouniqueaddr]/2: a member that may overlap another, which
       class layout does not do yet */
    rule("no_unique_address", AttributeMeaning::NotAnalysed, standard,
         subject_bit(AttributeSubject::DataMember),
         "non-bit-field non-static data members", "dcl.attr.nouniqueaddr"),
    /* [dcl.attr.fallthrough]/1 (also clang's and GCC's), [dcl.attr.likelihood]/1:
       of statements (statements.h) */
    rule("fallthrough", AttributeMeaning::Fallthrough, standard | vendor,
         subject_bit(AttributeSubject::Statement), "empty statements",
         "dcl.attr.fallthrough"),
    rule("likely", AttributeMeaning::Hint, standard,
         subject_bit(AttributeSubject::Statement), "statements",
         "dcl.attr.likelihood"),
    rule("unlikely", AttributeMeaning::Hint, standard,
         subject_bit(AttributeSubject::Statement), "statements",
         "dcl.attr.likelihood"),
    rule("assume", AttributeMeaning::Assume, standard | vendor,
         subject_bit(AttributeSubject::Statement), "empty statements",
         "ext:clang_later_edition_features"),
    rule("visibility", AttributeMeaning::Visibility, vendor, anything, "",
         "ext:gnu_attributes"),
    rule("abi_tag", AttributeMeaning::AbiTag, vendor, anything, "",
         "abi:mangle.abi-tag"),
    /* GCC's: diagnostics and promises about a function's parameters, its
       result or its calls that sema2 does not use: unused, deprecated,
       nonnull, returns_nonnull, alloc_size, alloc_align, malloc, pure,
       const, warn_unused_result, format, sentinel, access, nonstring,
       error and warning (a call's diagnostic); inlining and placement
       hints: cold, hot, leaf, artificial,
       externally_visible, nodebug, noipa, noclone, no_instrument_function
       and the sanitizers' */
    hint("unused"),
    hint("nonnull"),
    hint("returns_nonnull"),
    hint("alloc_size"),
    hint("alloc_align"),
    hint("malloc"),
    hint("pure"),
    hint("const"),
    hint("warn_unused_result"),
    hint("format"),
    hint("format_arg"),
    hint("sentinel"),
    hint("access"),
    hint("nonstring"),
    hint("error"),
    hint("warning"),
    hint("cold"),
    hint("hot"),
    hint("leaf"),
    hint("artificial"),
    hint("externally_visible"),
    hint("nodebug"),
    hint("noipa"),
    hint("noclone"),
    hint("no_instrument_function"),
    hint("no_sanitize"),
    hint("no_sanitize_address"),
    hint("no_sanitize_undefined"),
    hint("no_stack_protector"),
    /* (a C union's: clang ignores it in C++, "'transparent_union'
       attribute ignored") */
    hint("transparent_union"),
    /* x86-32's calling conventions: ignored on a target without them,
       "calling convention is not supported for this target"; Windows'
       dllimport and dllexport on another target likewise */
    hint("fastcall"),
    hint("stdcall"),
    hint("thiscall"),
    hint("cdecl"),
    hint("pascal"),
    hint("regparm"),
    hint("dllimport"),
    hint("dllexport"),
    /* clang's: diagnostics, hardening and LTO hints, a string for tools
       (annotate), flag_enum (-Wassign-enum), optnone (no optimization:
       the same results) and the thread-safety analysis's
       (-Wthread-safety) */
    hint("flag_enum"),
    hint("preferred_name"),
    hint("no_specializations"),
    hint("lifetimebound"),
    hint("availability"),
    hint("nomerge"),
    hint("not_tail_called"),
    hint("lto_visibility_public"),
    hint("no_speculative_load_hardening"),
    hint("speculative_load_hardening"),
    hint("optnone"),
    hint("unsafe_buffer_usage"),
    hint("require_explicit_initialization"),
    /* (its arguments are constant expressions, not analysed) */
    rule("annotate", AttributeMeaning::NotAnalysed, vendor, anything, "",
         "ext:gnu_attributes"),
    hint("capability"),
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
    hint("no_thread_safety_analysis"),
    /* GCC's and clang's more: the alias analysis vcc does not do
       (may_alias), promises about a pointer (noescape, assume_aligned,
       restrict, noalias, allocator), hints to an optimizer or a linker
       (flatten, minsize, noclone's kin, retain, tls_model, callback,
       min_vector_width), instrumentation vcc does not add, a tail call only
       a backtrace sees, and tools' and debuggers' annotations */
    hint("may_alias"),
    hint("noescape"),
    hint("assume_aligned"),
    hint("restrict"),
    hint("noalias"),
    hint("allocator"),
    hint("flatten"),
    hint("minsize"),
    hint("no_icf"),
    hint("no_reorder"),
    hint("no_split_stack"),
    hint("retain"),
    hint("tls_model"),
    hint("callback"),
    hint("min_vector_width"),
    hint("returns_twice"),
    hint("no_profile_instrument_function"),
    hint("no_sanitize_memory"),
    hint("no_sanitize_thread"),
    hint("disable_tail_calls"),
    hint("cfi_canonical_jump_table"),
    hint("analyzer_noreturn"),
    hint("swift_attr"),
    hint("preferred_type"),
    hint("uninitialized"),
    hint("enum_extensibility"),
    hint("novtable"),
    hint("reinitializes"),
    hint("malloc_span"),
    hint("noderef"),
    hint("modular_format"),
    hint("cf_returns_retained"),
    hint("cf_consumed"),
    hint("reentrant_capability"),
    hint("consumable"),
    hint("callable_when"),
    hint("set_typestate"),
    hint("test_typestate"),
    hint("param_typestate"),
    hint("return_typestate"),
    hint("consumable_auto_cast_state"),
    hint("consumable_set_state_on_read"),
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
    hint("code_align"),
    /* GCC's of a symbol, and mode, of the type declared */
    rule("weak", AttributeMeaning::Weak, vendor,
         function | subject_bit(AttributeSubject::Variable),
         "variables, functions, and classes", "ext:gnu_attributes", true),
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
    rule("noinline", AttributeMeaning::Noinline, vendor, function,
         "functions and statements", "ext:gnu_attributes", true),
    rule("aligned", AttributeMeaning::Aligned, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("packed", AttributeMeaning::Packed, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("mode", AttributeMeaning::Mode, vendor, anything, "",
         "ext:gnu_attributes", true),
    rule("vector_size", AttributeMeaning::Vector, vendor, anything, "",
         "ext:gnu_vector_size", true),
    rule("ext_vector_type", AttributeMeaning::Vector, vendor, anything, "",
         "ext:clang_ext_vector_type", true),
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
    if (subject == AttributeSubject::Type)
        return context.ill_formed(a.name, r.subclause,
                                  "'{}' attribute cannot be applied to types",
                                  named);
    if (r.subjects == subject_bit(AttributeSubject::Statement))
        return context.ill_formed(a.name, r.subclause,
                                  "'{}' attribute cannot be applied to a "
                                  "declaration",
                                  named);
    if (!r.elsewhere_ignored)
        return context.ill_formed(a.name, r.subclause,
                                  "'{}' attribute only applies to {}", named,
                                  r.applies_to);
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

/* [ext:gnu_attributes] constructor or destructor, alone or with a
   priority: "integer constant between 0 and 65535 inclusive" */
Checked at_start_or_exit(Context &context, const syntax::SyntaxAttribute &a,
                         AttributeMeaning meaning, AttributeEffects &effects)
{
    SyntaxElement only = syntax::attribute_only_argument(a.arguments);
    if (only) {
        uint64_t priority = UINT64_MAX;
        if (only.is_token() &&
            context.literal_kind(only) == LiteralKind::IntegerLiteral)
            priority = context.integer_literal_value(only);
        if (priority > 65535)
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "a constructor or destructor attribute "
                                   "with this priority");
        effects.symbol.priority = static_cast<uint16_t>(priority);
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
                  bool alignas_, AttributeEffects &effects)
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
            auto type = DeclarationRules(context).type_id(operand);
            if (!type)
                return type.failure();
            return expressions.measure(place, place, true, *type, none_value);
        }();
        if (!value)
            return value.failure();
        if (value->is_type_dependent() || value->is_value_dependent()) {
            if (effects.symbol.dependent_alignment)
                return context.not_yet(at, "dcl.align",
                                       "a second dependent alignment");
            effects.symbol.dependent_alignment = value->index();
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

/* an attribute with an effect, taken by the declaration */
Checked effect(Context &context, const syntax::SyntaxAttribute &a,
               AttributeMeaning meaning, AttributeEffects &effects)
{
    effects.at = a.name;
    switch (meaning) {
    case AttributeMeaning::Weak:
        effects.symbol.weak = true;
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
    case AttributeMeaning::Noinline:
        effects.symbol.noinline = true;
        return done;
    case AttributeMeaning::Overloadable:
        effects.symbol.overloadable = true;
        return done;
    case AttributeMeaning::Nothrow:
        effects.symbol.nothrow = true;
        return done;
    case AttributeMeaning::Constructor:
    case AttributeMeaning::Destructor:
        return at_start_or_exit(context, a, meaning, effects);
    case AttributeMeaning::Section: {
        auto name = string_argument(context, a);
        if (!name)
            return name.failure();
        effects.symbol.section = *name;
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
    case AttributeMeaning::Packed:
        if (a.arguments)
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "a packed attribute with arguments");
        effects.symbol.packed = true;
        return done;
    case AttributeMeaning::Aligned: {
        SyntaxElement operand = syntax::attribute_only_argument(a.arguments);
        if (a.arguments && !operand)
            return context.not_yet(a.name, "ext:gnu_attributes",
                                   "an aligned attribute of these arguments");
        return alignment(context, a.name, operand, false, effects);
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
        effects.vector = {
            .at = a.name,
            .size = size,
            .extended = context.attribute_token(a).names("ext_vector_type")};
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
                         true, *effects);
    }
    SourceReader::AttributeToken token = context.attribute_token(a);
    auto found = attribute_rule(context, a);
    DiagnosticText named;
    named.append(token.identifier.data());
    if (!found) {
        DiagnosticText what;
        context.format(what, "the attribute '{}'", named.text());
        return context.not_yet(a.name, "dcl.attr.grammar", what.text());
    }
    const AttributeRule &r = *found;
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
    case AttributeMeaning::Fallthrough:
        return done;
    /* (a parameter's may name another of the prototype's parameters,
       [basic.scope.param]) */
    case AttributeMeaning::NamesLock:
        if (subject != AttributeSubject::Parameter || !a.arguments)
            return done;
        return context.not_yet(a.name, "basic.scope.param",
                               "the lock a parameter's attribute names");
    /* (a statement's: attributed-statement.cpp) */
    case AttributeMeaning::Assume:
        if (subject == AttributeSubject::Statement)
            return done;
        return misplaced(context, a, r, named.text(), subject);
    case AttributeMeaning::Visibility:
        return visibility(context, a, subject, effects);
    case AttributeMeaning::Weak:
    case AttributeMeaning::Used:
    case AttributeMeaning::Constructor:
    case AttributeMeaning::Destructor:
    case AttributeMeaning::Section:
    case AttributeMeaning::Target:
    case AttributeMeaning::GnuInline:
    case AttributeMeaning::Nothrow:
    case AttributeMeaning::Overloadable:
    case AttributeMeaning::AlwaysInline:
    case AttributeMeaning::Noinline:
    case AttributeMeaning::Aligned:
    case AttributeMeaning::Packed:
    case AttributeMeaning::Mode:
    case AttributeMeaning::Vector:
        if (effects)
            return effect(context, a, r.meaning, *effects);
        /* (it changes nothing where a function is not declared) */
        if (r.meaning == AttributeMeaning::AlwaysInline ||
            r.meaning == AttributeMeaning::Noinline)
            return done;
        break;
    /* [abi:mangle.abi-tag]: a namespace's tags are not in its members'
       names (the namespace's name is) */
    case AttributeMeaning::AbiTag:
        if (subject == AttributeSubject::Namespace)
            return done;
        return context.not_yet(a.name, "abi:mangle.abi-tag",
                               "an abi_tag on a declaration other than a "
                               "namespace");
    case AttributeMeaning::NotAnalysed:
        break;
    }
    DiagnosticText what;
    context.format(what, "the attribute '{}'", named.text());
    return context.not_yet(a.name, r.subclause, what.text());
}

/* each attribute in turn, until one fails */
struct EachAttribute {
    Context &context;
    AttributeSubject subject = AttributeSubject::Declared;
    Optional<AttributeEffects &> effects;
    Optional<Failed> failed;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (failed)
            return;
        if (Checked checked = attribute(context, a, subject, effects); !checked)
            failed = checked.failure();
    }
};

struct FindNoreturn {
    Context &context;
    NoreturnAttribute found{};

    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (a.other)
            return;
        SourceReader::AttributeToken token = context.attribute_token(a);
        if (!token.names("noreturn"))
            return;
        if (token.scope == Namespace::None)
            found.standard = true;
        else
            found.vendor = true;
    }
};

struct FindVectorSize {
    Context &context;
    bool found = false;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        auto rule = attribute_rule(context, a);
        found = found || (rule && rule->meaning == AttributeMeaning::Vector);
    }
};

struct FindNonnull {
    Context &context;
    bool found = false;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (a.other)
            return;
        found = found || context.attribute_token(a).names("nonnull");
    }
};

} // namespace

bool has_nonnull(Context &context, SyntaxElement seq)
{
    FindNonnull find{.context = context};
    syntax::each_attribute(seq, find);
    return find.found;
}

bool has_vector_size(Context &context, SyntaxElement seq)
{
    FindVectorSize find{.context = context};
    syntax::each_attribute(seq, find);
    return find.found;
}

NoreturnAttribute noreturn_attribute(Context &context, SyntaxElement seq)
{
    FindNoreturn find{.context = context};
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

Checked dropped_attribute(Context &context, SyntaxElement declarator)
{
    auto token = context.dropped_attribute_after(SyntaxRef(declarator));
    if (!token)
        return done;
    for (const AttributeRule &r : rules)
        if (r.meaning == AttributeMeaning::NamesLock &&
            token->names(r.identifier))
            return context.not_yet(declarator, "basic.scope.param",
                                   "the lock a parameter's attribute names");
    return done;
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
    uint64_t bytes = **value;
    if (!bytes && alignas_)
        return 0;
    if (!std::has_single_bit(bytes))
        return context.ill_formed(at, "dcl.align",
                                  "requested alignment is not a power of 2");
    if (bytes > (1u << 28))
        return context.not_yet(at, "dcl.align", "an alignment this large");
    return static_cast<uint32_t>(bytes);
}

Checked strict_enough(Context &context, Location at,
                      const SymbolAttributes &asked, Type type)
{
    if (!asked.alignas_ || !asked.alignment || type.is_dependent())
        return done;
    if (auto reference = type.as_reference())
        type = reference->referred();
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
    if (each.failed)
        return *each.failed;
    return done;
}

} // namespace cplusplus::sema2
