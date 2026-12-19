/*
 * attribute-specifier.cpp: [dcl.attr.grammar] Attribute syntax and semantics,
 * with the argument rules of the standard attributes ([dcl.attr.depend] to
 * [dcl.attr.nouniqueaddr]).
 *
 *     attribute-specifier-seq:
 *         attribute-specifier-seq_opt attribute-specifier
 *
 * [dcl.attr.grammar]/5: an attribute-specifier-seq appertains to what its
 * syntactic context says; whether an attribute may apply to that is a
 * semantic rule, not checked here.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/declaration/attribute-names.h"

namespace cplusplus
{
namespace
{

/* returns_nonnull, alloc_size, alloc_align, nonnull: promises about a
   function's parameters and result that vcc does not use; pure, const:
   that a call has no side effects, which vcc does not use */
/* (transparent_union: C's, which clang ignores in C++, "'transparent_union'
   attribute ignored") */
constexpr auto gnu_without_effect = std::to_array<const char *>(
    {"nodebug", "unused", "deprecated", "returns_nonnull", "alloc_size",
     "alloc_align", "nonnull", "pure", "const", "transparent_union",
     /* x86-32 calling conventions: clang ignores them on a target without
        them, "calling convention is not supported for this target" */
     "fastcall", "stdcall", "thiscall", "cdecl", "pascal", "regparm",
     /* [ext:microsoft_declspec] "__declspec attribute 'dllexport' is not
        supported" on clang's target: ignored */
     "dllimport", "dllexport"});

/*
 * The attributes that change nothing vcc generates or lays out: they ask
 * for a diagnostic or describe the program to a tool.  Standard:
 * maybe_unused ([dcl.attr.unused]), nodiscard ([dcl.attr.nodiscard]),
 * deprecated ([dcl.attr.deprecated]), likely and unlikely
 * ([dcl.attr.likelihood]), none of which changes the program's meaning;
 * others by [dcl.attr.grammar]/6: "For an attribute-token (including an
 * attribute-scoped-token) not specified in this document, the behavior is
 * implementation-defined", here as GCC's and clang's.  GCC's, as
 * gnu::NAME: nodebug, unused, deprecated, returns_nonnull, alloc_size,
 * alloc_align, nonnull, pure, const; clang's, as clang::NAME (also _Clang::NAME):
 * preferred_name, no_specializations, lifetimebound, availability,
 * require_explicit_initialization, annotate (the names clang 23
 * knows in each namespace; another is an unknown attribute to clang).
 */
bool attribute_without_effect(const char *ns, size_t ns_length,
                              const char *name, size_t length)
{
    static const auto standard = std::to_array<const char *const>(
        {"maybe_unused", "nodiscard", "deprecated", "likely", "unlikely",
         /* removed by P3475R2: clang 23 ignores it (a warning) */
         "carries_dependency"});
    /* availability: platform versions, for diagnostics only;
       trivial_abi: a class-head's is the class's
       (class_head_has_trivial_abi), elsewhere clang ignores it */
    /* [impl.clang] nomerge: "calls ... are never merged", so that each
       keeps its own source location; what the program does is the same,
       and vcc has no way to ask code generation for it */
    static const auto clang = std::to_array<const char *const>(
        {"preferred_name", "no_specializations", "lifetimebound",
         "availability", "trivial_abi", "nomerge", "not_tail_called",
         /* hardening and LTO hints, optnone: no optimization, which
            changes no result */
         "lto_visibility_public", "no_speculative_load_hardening",
         "speculative_load_hardening", "optnone",
         /* -Wunsafe-buffer-usage */
         "unsafe_buffer_usage",
         /* a diagnostic for an aggregate member left out of an initializer
            (absl's ABSL_REQUIRE_EXPLICIT_INIT); a valid program gives it a
            value, so nothing is generated for the attribute */
         "require_explicit_initialization",
         /* a diagnostic for a variable whose initializer is not constant
            (absl's ABSL_CONST_INIT in C++17); nothing is generated for it */
         "require_constant_initialization",
         /* a string for a tool to read in the object file's metadata
            (googletest's GTEST_INTERNAL_DEPRECATE_AND_INLINE) */
         "annotate"});
    if (!ns_length) {
        for (const char *s : standard)
            if (name_is(name, length, s))
                return true;
    } else if (name_is(ns, ns_length, "gnu")) {
        for (const char *s : gnu_without_effect)
            if (name_is(name, length, s))
                return true;
    } else if (name_is(ns, ns_length, "msvc")) {
        /* (Microsoft attributes) the STL's: _MSVC_CONSTEXPR is
           [[msvc::constexpr]] (constexpr operator new and delete),
           lifetimebound, known_semantics and intrinsic describe a function
           to the optimizer or a diagnostic */
        static const auto msvc = std::to_array<const char *const>(
            {"constexpr", "lifetimebound", "known_semantics", "intrinsic"});
        for (const char *s : msvc)
            if (name_is(name, length, s))
                return true;
    } else if (name_is(ns, ns_length, "gsl")) {
        /* the Guidelines Support Library's: suppress silences a check,
           Owner and Pointer feed lifetime diagnostics */
        static const auto gsl =
            std::to_array<const char *const>({"suppress", "Owner", "Pointer"});
        for (const char *s : gsl)
            if (name_is(name, length, s))
                return true;
    } else if (name_is(ns, ns_length, "clang") ||
               name_is(ns, ns_length, "_Clang")) {
        for (const char *s : clang)
            if (name_is(name, length, s))
                return true;
        if (one_of(name, length, thread_safety))
            return true;
    }
    return false;
}
} // namespace

VPRIV bool gnu_attribute_without_effect(const char *name)
{
    for (const char *s : gnu_without_effect)
        if (!strcmp(name, s))
            return true;
    return false;
}

/*
 * The attribute-tokens with rules for a statement, by their identifier
 * (with or without the reserved __ around it, attribute_name):
 * [dcl.attr.likelihood] likely and unlikely, [dcl.attr.fallthrough]
 * fallthrough (also GNU's and clang's), clang's code_align and C++23's
 * assume (not in n4861).
 */
SemanticAnalysis::StatementAttribute
SemanticAnalysis::statement_attribute_at(TokenIndex t) const
{
    struct Row {
        const char *name;
        StatementAttribute attribute;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.name = "likely", .attribute = StatementAttribute::Likely},
        {.name = "unlikely", .attribute = StatementAttribute::Unlikely},
        {.name = "fallthrough", .attribute = StatementAttribute::Fallthrough},
        {.name = "code_align", .attribute = StatementAttribute::CodeAlign},
        {.name = "assume", .attribute = StatementAttribute::Assume},
        {.name = "musttail", .attribute = StatementAttribute::Musttail},
        {.name = "always_inline", .attribute = StatementAttribute::Inlining},
        {.name = "noinline", .attribute = StatementAttribute::Inlining},
        {.name = "forceinline", .attribute = StatementAttribute::Inlining},
    });
    OwnedBuffer spelling;
    tokens.spelling(t, spelling.get());
    const char *name = {};
    size_t length = 0;
    attribute_name(spelling, &name, &length);
    for (const Row &r : rows)
        if (name_is(name, length, r.name))
            return r.attribute;
    return StatementAttribute::Other;
}

/* [ext:gnu_attributes] clang::preserve_most, clang::preserve_all and
   clang::no_destroy, the gnu-attribute's flag; none for another attribute */
static GnuFlags preserve_flag(const char *ns, size_t ns_length,
                              const char *name, size_t length)
{
    if (!name_is(ns, ns_length, "clang") && !name_is(ns, ns_length, "_Clang"))
        return {};
    if (name_is(name, length, "preserve_most"))
        return GnuFlag::PreserveMost;
    if (name_is(name, length, "preserve_all"))
        return GnuFlag::PreserveAll;
    if (name_is(name, length, "no_destroy"))
        return GnuFlag::NoDestroy;
    return {};
}

/*
 * [dcl.attr.grammar]/4: "Each attribute-specifier-seq is said to appertain
 * to some entity or statement, identified by the syntactic context where
 * it appears."  Whether every attribute of the attribute-specifier (or
 * -seq, or the list) at n is one that changes nothing vcc generates
 * (attribute_without_effect): only then may a declaration that has no rules
 * for attributes leave them out.
 */
bool SemanticAnalysis::attributes_without_effect(SyntaxElement n) const
{
    GnuFlags flags;
    return attributes_as_gnu(n, flags) && !flags;
}

/* The same, also accepting [dcl.attr.noreturn] noreturn (and
   gnu::noreturn), whose GCC flag goes into flags: GCC's noreturn says
   the same */
bool SemanticAnalysis::attributes_as_gnu(SyntaxElement n, GnuFlags &flags) const
{
    /* [dcl.attr.grammar]/6: "For an attribute-token (including an
       attribute-scoped-token) not specified in this document, the behavior is
       implementation-defined"; clang ignores one it does not know (a
       warning), whose __has_cpp_attribute is 0 */
    bool is_attribute_syntax =
        !n.is_token() &&
        n.is(SyntaxKind::AttributeSpecifierSeq, SyntaxKind::AttributeSpecifier,
             SyntaxKind::AttributeList, SyntaxKind::Attribute);
    auto ignorable = [&](const char *ns, size_t ns_length, const char *name,
                         size_t length) {
        /* clang::reinitializes: for use-after-move checkers only */
        bool reinitializes = in_member_declaration &&
                             name_is(ns, ns_length, "clang") &&
                             name_is(name, length, "reinitializes");
        /* [impl.clang] clang::musttail (and gnu::) promises a tail call, which
           code generation does not give everywhere: never ignored, though
           __has_cpp_attribute may answer 0 for it */
        if ((name_is(ns, ns_length, "clang") ||
             name_is(ns, ns_length, "_Clang") ||
             name_is(ns, ns_length, "gnu")) &&
            name_is(name, length, "musttail"))
            return false;
        return reinitializes ||
               attribute_without_effect(ns, ns_length, name, length) ||
               (is_attribute_syntax &&
                cpp_attribute_value(tokens.files.behavior, ns, ns_length, name,
                                    length) == 0);
    };
    OwnedArray<SyntaxElement> work;
    work.append(n);
    while (!work.empty()) {
        SyntaxElement c = work.back();
        work.resize(work.size() - 1);
        if (c.is_token()) {
            TokenKind k = tokens[c.token()].kind;
            if (k == TokenKind::OperatorOrPunctuator)
                continue; /* [ [ , ] ] */
            OwnedBuffer spelling;
            tokens.spelling(c.token(), spelling.get());
            const char *name = {};
            size_t length = 0;
            attribute_name(spelling, &name, &length);
            if (name_is(name, length, "noreturn")) {
                flags |= GnuFlag::Noreturn;
                continue;
            }
            if (name_is(name, length, "no_unique_address")) {
                flags |= GnuFlag::NoUniqueAddress;
                continue;
            }
            if (!ignorable("", 0, name, length))
                return false;
            continue;
        }
        if (c.is(SyntaxKind::AttributeSpecifier) && c.size() > 2 &&
            first_element(c.elements(2)).is(SyntaxKind::AttributeUsingPrefix)) {
            /* [dcl.attr.grammar]/3: "If an attribute-specifier contains an
               attribute-using-prefix, ... each attribute-token in that
               attribute-list is treated as if its identifier were prefixed
               with N::" */
            auto prefix = first_element(c.elements(2));
            SyntaxElement spelled = first_element(prefix.elements(1));
            if (prefix.size() != 3 || !spelled.is_token())
                return false;
            OwnedBuffer ns_spelling;
            tokens.spelling(spelled.token(), ns_spelling.get());
            const char *ns = {};
            size_t ns_length = 0;
            attribute_name(ns_spelling, &ns, &ns_length);
            OwnedArray<SyntaxElement> names;
            for (auto child : c.elements(3))
                names.append(child);
            while (!names.empty()) {
                SyntaxElement a = names.back();
                names.resize(names.size() - 1);
                bool with_arguments = false;
                if (!a.is_token()) {
                    auto an = a;
                    if (an.is(SyntaxKind::AttributeList)) {
                        for (SyntaxElement each : an.elements())
                            names.append(each);
                        continue;
                    }
                    /* an attribute: its token and an argument clause,
                       which none of these takes for anything vcc
                       generates */
                    if (!an.is(SyntaxKind::Attribute) || !an.size() ||
                        !first_element(a.elements()).is_token())
                        return false;
                    /* (an empty clause "()" is none: clang takes it) */
                    with_arguments =
                        an.size() > 1 &&
                        last_element(an.elements()).end_token() -
                                last_element(an.elements()).first_token() >
                            2;
                    a = first_element(a.elements());
                }
                if (tokens[a.token()].kind == TokenKind::OperatorOrPunctuator)
                    continue; /* , ] ] */
                OwnedBuffer spelling;
                tokens.spelling(a.token(), spelling.get());
                const char *name = {};
                size_t length = 0;
                attribute_name(spelling, &name, &length);
                GnuFlags kept = preserve_flag(ns, ns_length, name, length);
                if (kept && with_arguments)
                    return false;
                if (name_is(ns, ns_length, "gnu") &&
                    name_is(name, length, "noreturn"))
                    flags |= GnuFlag::Noreturn;
                else if (kept)
                    flags |= kept;
                else if (!ignorable(ns, ns_length, name, length))
                    return false;
            }
            continue;
        }
        if (c.is(SyntaxKind::AttributeSpecifierSeq,
                 SyntaxKind::AttributeSpecifier, SyntaxKind::AttributeList)) {
            for (auto child : c.elements())
                work.append(child);
            continue;
        }
        if (c.is(SyntaxKind::Attribute)) {
            /* the token and an attribute-argument-clause, which none of
               these takes for anything vcc generates */
            if (!c.size() ||
                first_element(c.elements()).is(SyntaxKind::Attribute))
                return false;
            /* (the attributes that stand for a flag take none: clang's
               "attribute takes no arguments") */
            SyntaxElement head = first_element(c.elements());
            if (c.size() > 1 && head.is(SyntaxKind::AttributeScopedToken) &&
                head.size() == 3 && first_element(head.elements()).is_token() &&
                last_element(head.elements()).is_token()) {
                OwnedBuffer head_ns, head_name;
                tokens.spelling(first_element(head.elements()).token(),
                                head_ns.get());
                tokens.spelling(last_element(head.elements()).token(),
                                head_name.get());
                const char *ns = {}, *name = {};
                size_t ns_length = 0, length = 0;
                attribute_name(head_ns, &ns, &ns_length);
                attribute_name(head_name, &name, &length);
                SyntaxElement clause = last_element(c.elements());
                if (preserve_flag(ns, ns_length, name, length) &&
                    clause.end_token() - clause.first_token() > 2)
                    return false;
            }
            work.append(first_element(c.elements()));
            continue;
        }
        if (!c.is(SyntaxKind::AttributeScopedToken) || c.size() != 3 ||
            !first_element(c.elements()).is_token() ||
            !last_element(c.elements()).is_token())
            /* an attribute-using-prefix, an alignment-specifier */
            return false;
        OwnedBuffer ns_spelling, spelling;
        tokens.spelling(first_element(c.elements()).token(), ns_spelling.get());
        tokens.spelling(last_element(c.elements()).token(), spelling.get());
        const char *ns = {}, *name = {};
        size_t ns_length = 0, length = 0;
        attribute_name(ns_spelling, &ns, &ns_length);
        attribute_name(spelling, &name, &length);
        if (name_is(ns, ns_length, "gnu") &&
            name_is(name, length, "noreturn")) {
            flags |= GnuFlag::Noreturn;
            continue;
        }
        if (GnuFlags kept = preserve_flag(ns, ns_length, name, length)) {
            flags |= kept;
            continue;
        }
        if (!ignorable(ns, ns_length, name, length))
            return false;
    }
    return true;
}

/* [ext:gnu_attributes] the same for a gnu-attribute-specifier (or its
   list): each attribute's name one of attribute_without_effect's gnu
   names, its arguments ignored */
bool SemanticAnalysis::gnu_attributes_without_effect(SyntaxElement n) const
{
    OwnedArray<SyntaxElement> work;
    work.append(n);
    bool any = false;
    while (!work.empty()) {
        SyntaxElement c = work.back();
        work.resize(work.size() - 1);
        SyntaxElement name_token = c;
        if (!c.is_token()) {
            if (c.is(SyntaxKind::GnuAttributeSpecifier,
                     SyntaxKind::GnuAttributeList,
                     SyntaxKind::AttributeSpecifierSeq)) {
                for (auto child : c.elements())
                    work.append(child);
                continue;
            }
            if (c.is(SyntaxKind::AttributeUsingPrefix))
                continue;
            /* an attribute with arguments: its name first */
            if (!c.is(SyntaxKind::GnuAttribute) || !c.size() ||
                !first_element(c.elements()).is_token())
                return false;
            name_token = first_element(c.elements());
            /* visibility("default") (libc++'s _LIBCPP_EXPORTED_FROM_ABI):
               the visibility every symbol vcc emits has already
               (gnu_attribute_specifier's rule) */
            OwnedBuffer spelling, value;
            tokens.spelling(name_token.token(), spelling.get());
            const char *name = {};
            size_t length = 0;
            attribute_name(spelling, &name, &length);
            if (name_is(name, length, "visibility")) {
                SyntaxElement argument;
                if (c.size() == 4)
                    argument = first_element(c.elements(2));
                if (!argument || !argument.is_token())
                    return false;
                tokens.spelling(argument.token(), value.get());
                if (value.size() != 9 || memcmp(value.data(), "\"default\"", 9))
                    return false;
                any = true;
                continue;
            }
        }
        /* __attribute__ ( ( , ) ): not names; nor an attribute-namespace */
        if (tokens[name_token.token()].kind != TokenKind::Identifier ||
            is_operator(tokens[name_token.token() + 1],
                        PreprocessingOpOrPunc::ColonColon))
            continue;
        OwnedBuffer spelling;
        tokens.spelling(name_token.token(), spelling.get());
        const char *name = {};
        size_t length = 0;
        attribute_name(spelling, &name, &length);
        /* clang's attributes have a GNU spelling too */
        if (!attribute_without_effect("gnu", 3, name, length) &&
            !attribute_without_effect("clang", 5, name, length))
            return false;
        any = true;
    }
    return any;
}

/* whether every token of every attribute-argument-clause at c is a string
   literal, a parenthesis or a comma: a message ([dcl.attr.deprecated]/1,
   [dcl.attr.nodiscard]/1, [ext:gnu_attributes] no_specializations), which
   names nothing analysis would have to check */
bool SemanticAnalysis::attribute_arguments_are_messages(SyntaxElement c) const
{
    if (c.is_token())
        return true;
    if (!c.is(SyntaxKind::AttributeArgumentClause)) {
        for (auto child : c.elements())
            if (!attribute_arguments_are_messages(child))
                return false;
        return true;
    }
    for (TokenIndex t = c.first_token(); t < c.end_token(); t++) {
        const Token &x = tokens[t];
        if (x.kind == TokenKind::Literal &&
            x.literal == LiteralKind::StringLiteral)
            continue;
        if (x.kind != TokenKind::OperatorOrPunctuator)
            return false;
        PreprocessingOpOrPunc op =
            preprocessing_op_or_punc_primary(x.op_or_punc);
        if (op != PreprocessingOpOrPunc::LeftParenthesis &&
            op != PreprocessingOpOrPunc::RightParenthesis &&
            op != PreprocessingOpOrPunc::Comma)
            return false;
    }
    return true;
}

/* a class-head's attribute-specifier-seq, attribute-specifier or
   gnu-attribute-specifier at c of attributes without effect only */
bool SemanticAnalysis::has_visibility_attribute(SyntaxElement c) const
{
    if (c.is_token())
        return false;
    /* (by identifier number: visibility or __visibility__, attribute_name's
       two spellings of it) */
    uint32_t plain = tokens.files.identifiers.intern("visibility", 10) + 1;
    uint32_t reserved =
        tokens.files.identifiers.intern("__visibility__", 14) + 1;
    for (TokenIndex t = c.first_token(); t < c.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t id = tokens.identifier(t);
        if (id == plain || id == reserved)
            return true;
    }
    return false;
}
namespace
{

/* the diagnostic of an attribute that cannot appertain to subject */
const char *does_not_apply(AttributeSubject subject)
{
    switch (subject) {
    case AttributeSubject::Variable:
        return "this attribute does not apply to a variable";
    case AttributeSubject::Function:
        return "this attribute does not apply to a function";
    case AttributeSubject::Class:
        return "this attribute does not apply to a class";
    case AttributeSubject::Enumeration:
        return "this attribute does not apply to an enumeration";
    case AttributeSubject::DataMember:
        return "this attribute does not apply to a data member";
    case AttributeSubject::Statement:
        return "this attribute does not apply to a statement";
    case AttributeSubject::Other:
        break;
    }
    return "this attribute does not apply here";
}
} // namespace

void SemanticAnalysis::attribute_uses(SyntaxElement c,
                                      OwnedArray<AttributeUse> &out) const
{
    /* each element, and whether it is within GCC's syntax (__attribute__,
       [[gnu::...]] lists), where a name without a namespace is GCC's */
    struct Pending {
        SyntaxElement e;
        bool gnu;
    };
    OwnedArray<Pending> work;
    work.append({.e = c, .gnu = c.is(SyntaxKind::GnuAttributeSpecifier)});
    while (!work.empty()) {
        Pending p = work.back();
        work.resize(work.size() - 1);
        SyntaxElement e = p.e;
        AttributeUse use;
        use.at = e;
        /* [dcl.align]/1: "An alignment-specifier may be applied to a
           variable or to a class data member" (and to a class, [dcl.align]/1
           of C++23 by CWG2354; not to an enumeration) */
        if (e.is(SyntaxKind::AlignmentSpecifier)) {
            use.rule.known = true;
            use.rule.subclause = "dcl.align";
            use.rule.subjects = AttributeSubject::Variable |
                                AttributeSubject::DataMember |
                                AttributeSubject::Class;
            use.rule.flag = GnuFlag::Aligned;
            out.append(use);
            continue;
        }
        if (e.is_node() &&
            !e.is(SyntaxKind::Attribute, SyntaxKind::GnuAttribute)) {
            bool gnu = p.gnu || e.is(SyntaxKind::GnuAttributeSpecifier);
            if (!e.is(SyntaxKind::AttributeUsingPrefix))
                for (auto child : e.elements())
                    work.append({.e = child, .gnu = gnu});
            continue;
        }
        /* an attribute: its attribute-token, attribute-namespace :: name
           or name */
        SyntaxElement name_token = e;
        TokenIndex ns;
        if (e.is_node()) {
            name_token = first_element(e.elements());
            if (name_token.is(SyntaxKind::AttributeScopedToken) &&
                name_token.size() == 3) {
                ns = first_element(name_token.elements()).token();
                name_token = last_element(name_token.elements());
            }
            if (!name_token.is_token()) {
                out.append(use);
                continue;
            }
        } else if (tokens[e.token()].kind != TokenKind::Identifier ||
                   is_operator(tokens[e.token() + 1],
                               PreprocessingOpOrPunc::ColonColon)) {
            /* punctuation, __attribute__, an attribute-namespace */
            continue;
        }
        OwnedBuffer spelling;
        tokens.spelling(name_token.token(), spelling.get());
        const char *name = {};
        size_t length = 0;
        attribute_name(spelling, &name, &length);
        /* GCC's __attribute__ and [[gnu::NAME]], clang's [[clang::NAME]] */
        bool standard_syntax = !p.gnu && !e.is(SyntaxKind::GnuAttribute);
        OwnedBuffer ns_spelling;
        if (ns)
            tokens.spelling(ns, ns_spelling.get());
        if (standard_syntax && !ns) {
            if (Optional<const StandardAttribute &> a =
                    find_standard_attribute(name, length)) {
                use.rule.known = true;
                use.rule.subclause = a->subclause;
                use.rule.subjects = a->subjects;
            }
        } else if (!ns ||
                   name_is(ns_spelling.data(), ns_spelling.size(), "gnu") ||
                   name_is(ns_spelling.data(), ns_spelling.size(), "clang")) {
            use.rule = gnu_attribute_rule_named(name, length);
            if (!use.rule.known &&
                (attribute_without_effect("gnu", 3, name, length) ||
                 attribute_without_effect("clang", 5, name, length))) {
                use.rule.known = true;
                use.rule.subjects = AttributeSubjects::all();
            }
        }
        out.append(use);
    }
}

AnalysisResult SemanticAnalysis::attributes_appertain(SyntaxElement c,
                                                      AttributeSubject subject,
                                                      GnuFlags &flags)
{
    OwnedArray<AttributeUse> uses;
    attribute_uses(c, uses);
    for (const AttributeUse &use : uses) {
        if (!use.rule.known)
            return not_supported_because(use.at, "dcl.attr.grammar",
                                         "an attribute analysis has no rule "
                                         "for here");
        /* [impl.clang] internal_linkage elsewhere is ignored ("only
           applies to variables, functions, and classes", a warning) */
        if (!use.rule.subjects.has(subject) &&
            use.rule.flag == GnuFlag::InternalLinkage)
            continue;
        if (!use.rule.subjects.has(subject))
            return ill_formed(use.at, does_not_apply(subject),
                              use.rule.subclause);
        flags |= use.rule.flag;
    }
    return AnalysisResult::WellFormed;
}

/* [dcl.enum]/1: "The optional attribute-specifier-seq in the enum-head and
   the opaque-enum-declaration appertains to the enumeration" */
AnalysisResult SemanticAnalysis::enum_head_attributes(SyntaxElement c,
                                                      EnumPacking &packing)
{
    GnuFlags flags;
    VTRY(r, attributes_appertain(c, AttributeSubject::Enumeration, flags));
    /* [ext:gnu_attributes] packed: the smallest underlying type
       (EnumerationDefinition::choose_underlying) */
    if (flags.has(GnuFlag::Packed)) {
        packing = EnumPacking::Packed;
        flags -= GnuFlag::Packed;
    }
    /* [ext:gnu_attributes] visibility has no effect on an enumeration's
       own declaration */
    flags -= GnuFlag::DefaultVisibility;
    flags -= GnuFlag::HiddenVisibility;
    /* aligned: the enumeration's layout */
    if (flags)
        return not_supported_because(
            c, "dcl.enum", "a layout or symbol attribute of an enumeration");
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::class_head_attributes_without_effect(
    SyntaxElement c) const
{
    if (c.is_token() || has_visibility_attribute(c))
        return false;
    if (c.is(SyntaxKind::GnuAttributeSpecifier)) {
        /* clang's error on a class: it applies to global variables alone */
        for (TokenIndex t = c.first_token(); t < c.end_token(); t++) {
            if (tokens[t].kind != TokenKind::Identifier)
                continue;
            OwnedBuffer spelling;
            tokens.spelling(t, spelling.get());
            const char *name = {};
            size_t length = 0;
            attribute_name(spelling, &name, &length);
            if (name_is(name, length, "require_constant_initialization"))
                return false;
        }
        return gnu_attributes_without_effect(c);
    }
    if (c.is(SyntaxKind::AttributeSpecifier))
        return attributes_without_effect(c);
    if (!c.is(SyntaxKind::AttributeSpecifierSeq))
        return false;
    for (auto child : c.elements())
        if (!class_head_attributes_without_effect(child))
            return false;
    return true;
}

/* [dcl.align]/1: whether c is an attribute-specifier-seq of
   alignment-specifiers and attributes without effect only
   ([[nodiscard]] alignas(16), llvm's Repeated) */
bool SemanticAnalysis::alignment_attribute_seq(SyntaxElement c) const
{
    if (!c.is(SyntaxKind::AttributeSpecifierSeq))
        return false;
    for (auto k : c.elements())
        if (!k.is(SyntaxKind::AlignmentSpecifier) &&
            !class_head_attributes_without_effect(k))
            return false;
    return true;
}

/* [ext:clang_ptrauth_vtable_pointer] whether the attribute a (an
   attribute node) is clang::ptrauth_vtable_pointer */
bool SemanticAnalysis::ptrauth_vtable_attribute(SyntaxElement a) const
{
    if (a.is_token() || !a.is(SyntaxKind::Attribute) || !a.size())
        return false;
    SyntaxElement scoped = first_element(a.elements());
    if (scoped.is_token() || !scoped.is(SyntaxKind::AttributeScopedToken) ||
        scoped.size() != 3)
        return false;
    OwnedBuffer ns_spelling, spelling;
    tokens.spelling(first_element(scoped.elements()).token(),
                    ns_spelling.get());
    tokens.spelling(last_element(scoped.elements()).token(), spelling.get());
    const char *ns = {}, *name = {};
    size_t ns_length = 0, length = 0;
    attribute_name(ns_spelling, &ns, &ns_length);
    attribute_name(spelling, &name, &length);
    return name_is(ns, ns_length, "clang") &&
           name_is(name, length, "ptrauth_vtable_pointer");
}

} // namespace cplusplus
