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
       hints: always_inline, noinline, cold, hot, leaf, artificial,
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
    hint("always_inline"),
    hint("noinline"),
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

Checked attribute(Context &context, const syntax::SyntaxAttribute &a,
                  AttributeSubject subject)
{
    /* [dcl.align]: an alignment-specifier changes a layout */
    if (a.other)
        return context.not_yet(a.other, "dcl.align", "an alignment-specifier");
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
    /* GCC's visibility ("default"): a symbol's default visibility */
    case AttributeMeaning::Visibility: {
        SyntaxElement only = syntax::attribute_only_argument(a.arguments);
        if (only && only.is_token() && context.spells(only, "\"default\""))
            return done;
        return context.not_yet(a.name, "ext:gnu_attributes",
                               "a visibility other than default");
    }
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
    Optional<Failed> failed;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (failed)
            return;
        if (Checked checked = attribute(context, a, subject); !checked)
            failed = checked.failure();
    }
};

struct FindNoreturn {
    Context &context;
    bool found = false;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (a.other)
            return;
        SourceReader::AttributeToken token = context.attribute_token(a);
        found = found ||
                (token.scope == Namespace::None && token.names("noreturn"));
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

bool has_noreturn(Context &context, SyntaxElement seq)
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

Checked attributes(Context &context, SyntaxElement seq,
                   AttributeSubject subject)
{
    EachAttribute each{.context = context, .subject = subject, .failed = {}};
    syntax::each_attribute(seq, each);
    if (each.failed)
        return *each.failed;
    return done;
}

} // namespace cplusplus::sema2
