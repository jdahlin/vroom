/*
 * semantic-analysis.cpp: the analysis of a translation unit, declaration
 * by declaration, and the result for what has no rules yet
 * (doc/PLAN-cxx-sema.md).
 *
 * The rules themselves are in the file of their subclause, beside the
 * grammar: a function of semantic_analysis named as the nonterminal.
 * Here is only what calls them.  A nonterminal without such a function is
 * `unsupported` with the subclause that defines it; nothing is concluded
 * about its declaration, and no diagnostic is issued.
 */
#include <algorithm>
#include <array>
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "common/span.h"

namespace cplusplus
{

const char *analysis_result_name(AnalysisResult result)
{
    switch (result) {
    case AnalysisResult::WellFormed:
        return "well-formed";
    case AnalysisResult::IllFormed:
        return "ill-formed";
    case AnalysisResult::Unsupported:
        return "unsupported";
    case AnalysisResult::NotParsed:
        return "not-parsed";
    }
    return "";
}

SemanticAnalysis::SemanticAnalysis(const SyntaxTree &tree, TokenStream &tokens,
                                   const Parser &p,
                                   DiagnosticConsumer &diagnostics)
    : tree(tree), tokens(tokens), syntax_parser(p), diagnostics(diagnostics),
      syntax_cx(tree, tokens, p)
{
    unsupported.append(UnsupportedConstruct());
}

AnalysisResult SemanticAnalysis::not_supported(SyntaxRef n, CallSite where)
{
    return not_supported(n, syntax_kind_subclause(n.kind()), where);
}

AnalysisResult SemanticAnalysis::not_supported(SyntaxRef n,
                                               const char *subclause,
                                               CallSite where)
{
    UnsupportedConstruct u;
    u.node = n;
    u.subclause = subclause;
    u.file = where.file;
    u.line = where.line;
    u.function = where.function;
    u.argument_dependent = argument_named;
    /* an extension's construct is named by its source text (the first
       tokens), so the error says what it is */
    if (!strncmp(subclause, "ext.", 4) && n.index()) {
        const SyntaxNode &s = tree[n];
        OwnedBuffer text;
        size_t tokens_named = 0;
        for (TokenIndex t = s.first_token;
             t < s.end_token && tokens_named < 16 && text.size() < 100; t++) {
            if (text.size())
                common::buffer_string_append(text.get(), " ");
            tokens.spelling(t, text.get());
            tokens_named++;
        }
        if (text.size() && tokens_named == 16)
            common::buffer_string_append(text.get(), " ...");
        if (text.size()) {
            OwnedString &named = detail_texts.make(text.data(), text.size());
            u.detail = named.c_str();
        }
    }
    unsupported.append(u);
    return AnalysisResult::Unsupported;
}

void SemanticAnalysis::name_lookup_detail(TokenIndex t,
                                          const LookupResult &found)
{
    if (found.unknown &&
        found.unknown_by != EntityDetails::HeldCause::Refused) {
        name_held_detail(t, found.unknown_by);
        last_unsupported_held_by(found.unknown_entity);
    } else if (found.unknown_entity &&
               entity_table[found.unknown_entity].template_record &&
               !entity_table[found.unknown_entity].held_by_template)
        /* [temp.dep.constexpr]/2: in a template's own declaration, only
           the parameter's bare name as an array bound is represented
           (value_parameter_named) */
        name_unsupported_detail(t, "is a non-type template parameter in an "
                                   "expression of a declarator's type");
    else if (found.unknown_entity) {
        name_unsupported_detail(t, "is declared by a declaration with no "
                                   "rules yet");
        last_unsupported_held_by(found.unknown_entity);
    } else {
        if (found.unknown)
            name_unsupported_detail(t, "has no declaration the analysis knows: "
                                       "a scope it was searched in has names "
                                       "analysis did not follow");
        else
            name_unsupported_detail(t, "has no declaration the analysis knows: "
                                       "no scope has it");
        /* only declarations in error may declare it: a follow-on */
        if (tokens[t].kind == TokenKind::Identifier &&
            unparsed_declarers_in_error(tokens.identifier(t)))
            unsupported[unsupported.size() - 1].follows_error = true;
        /* (or an ill-formed member of the specialization being
           instantiated may) */
        if (tokens[t].kind == TokenKind::Identifier &&
            ill_formed_member_may_declare(tokens.identifier(t))) {
            unsupported[unsupported.size() - 1].follows_error = true;
            unsupported[unsupported.size() - 1].follows_ill_formed_member =
                true;
        }
    }
}

namespace
{
/* whether the tokens [first, end) may declare the name
   (SemanticAnalysis::unparsed_may_declare) */
bool range_may_declare(TokenStream &tokens, const Parser &parser,
                       TokenIndex first, TokenIndex end, uint32_t name)
{
    /* [namespace.udir]/2, [namespace.udecl]/1: a using-directive or
       using-declaration in a class or block scope (inside braces that are
       no namespace's body) brings no name into a namespace */
    auto keyword = [&](TokenIndex t, StandardKeyword k) {
        return tokens[t].kind == TokenKind::Keyword &&
               parser.keyword_of(tokens[t]) == k;
    };
    uint32_t other_braces = 0;
    OwnedArray<bool> opened;
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind == TokenKind::Identifier &&
            tokens.identifier(t) == name)
            return true;
        if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftBrace)) {
            bool body = false;
            if (t > first && keyword(t - 1, StandardKeyword::Namespace))
                body = true;
            if (t > first + 1 && tokens[t - 1].kind == TokenKind::Identifier &&
                keyword(t - 2, StandardKeyword::Namespace))
                body = true;
            opened.append(body);
            if (!body)
                other_braces++;
            continue;
        }
        if (is_operator(tokens[t], PreprocessingOpOrPunc::RightBrace)) {
            if (opened.empty())
                continue;
            if (!opened.back())
                other_braces--;
            opened.resize(opened.size() - 1);
            continue;
        }
        if (other_braces)
            continue;
        if (keyword(t, StandardKeyword::Using) ||
            keyword(t, StandardKeyword::Namespace))
            return true;
    }
    return false;
}
} // namespace

bool SemanticAnalysis::unparsed_may_declare(uint32_t name) const
{
    return std::any_of(unparsed_declarations.begin(),
                       unparsed_declarations.end(),
                       [&](const UnparsedRange &u) {
                           return range_may_declare(tokens, syntax_parser,
                                                    u.first, u.end, name);
                       });
}

/* whether an unparsed declaration at scope may declare a name of
   namespace target: it is in target or encloses it (a namespace definition
   in it), or encloses a namespace a using-directive nominates, or it is in
   no namespace */
bool SemanticAnalysis::unparsed_scope_reaches(sema::Scope scope,
                                              sema::Scope target) const
{
    if (!is_namespace(declared_or_none(scope)) || scope.encloses(target))
        return true;
    return std::any_of(using_directives.begin(), using_directives.end(),
                       [&](const UsingDirectiveRecord &u) {
                           return scope.encloses(u.nominated);
                       });
}

bool SemanticAnalysis::unparsed_may_declare_visible(
    uint32_t name, const OwnedArray<sema::Scope> &spaces) const
{
    sema::Scope here = current_scope.innermost_namespace();
    auto visible = [&](sema::Scope scope) {
        return unparsed_scope_reaches(scope, here) ||
               std::any_of(spaces.begin(), spaces.end(),
                           [&](sema::Scope s) { return scope.encloses(s); });
    };
    return std::any_of(unparsed_declarations.begin(),
                       unparsed_declarations.end(),
                       [&](const UnparsedRange &u) {
                           return visible(u.scope.value()) &&
                                  range_may_declare(tokens, syntax_parser,
                                                    u.first, u.end, name);
                       });
}

bool SemanticAnalysis::unparsed_may_declare_in(uint32_t name,
                                               sema::Scope nominated) const
{
    /* (a class's members are declared in it, or by a declaration in its
       namespace that defines it) */
    sema::Scope target = nominated;
    if (!is_namespace(declared_or_none(target)))
        target = target.innermost_namespace();
    for (const UnparsedRange &u : unparsed_declarations) {
        if (!unparsed_scope_reaches(u.scope.value(), target) ||
            !range_may_declare(tokens, syntax_parser, u.first, u.end, name))
            continue;
        /* [namespace.memdef]/2: a declaration of an enclosing namespace
           declares no new member of target unless it opens a namespace
           definition, or target reaches its own namespace by a
           using-directive (X::X() at the global scope declares no X of
           N::N) */
        bool strictly_enclosing =
            is_namespace(declared_or_none(index_of(u.scope))) &&
            u.scope != target && u.scope.value().encloses(target);
        if (!strictly_enclosing)
            return true;
        /* ([namespace.qual]/2: the directives qualified lookup in target
           follows are those of target, or of a namespace inline in it) */
        for (const UsingDirectiveRecord &d : using_directives)
            if (target.encloses(d.scope) &&
                u.scope.value().encloses(d.nominated))
                return true;
        for (TokenIndex t = u.first; t < u.end; t++)
            if (tokens[t].kind == TokenKind::Keyword &&
                syntax_parser.keyword_of(tokens[t]) ==
                    StandardKeyword::Namespace)
                return true;
    }
    return false;
}

bool SemanticAnalysis::ill_formed_member_may_declare(uint32_t name) const
{
    bool may = false;
    for (const UnparsedRange &u : ill_formed_instantiated_members)
        may = may ||
              range_may_declare(tokens, syntax_parser, u.first, u.end, name);
    return may;
}

bool SemanticAnalysis::unparsed_declarers_in_error(uint32_t name) const
{
    bool spelled = false;
    for (const UnparsedRange &u : unparsed_declarations) {
        if (!range_may_declare(tokens, syntax_parser, u.first, u.end, name))
            continue;
        if (!u.erroneous)
            return false;
        /* (one that may bring in any name, by using or namespace, does
           not say this one is its) */
        for (TokenIndex t = u.first; t < u.end && !spelled; t++)
            spelled = tokens[t].kind == TokenKind::Identifier &&
                      tokens.identifier(t) == name;
    }
    return spelled;
}

/* the last refusal's name was held by a declaration that was not
   analysed for another reason than a missing rule */
void SemanticAnalysis::name_held_detail(TokenIndex t,
                                        EntityDetails::HeldCause by)
{
    if (by == EntityDetails::HeldCause::IllFormed)
        name_unsupported_detail(
            t, "is declared by a declaration that is ill-formed");
    else if (by == EntityDetails::HeldCause::NotParsed)
        name_unsupported_detail(
            t, "is declared by a declaration that is not parsed");
}

namespace
{
/* what a template-id's name is when it is no template of the kind used
   ([temp.names]/1), for the detail of the refusal */
const char *template_name_names(const Entity &e)
{
    switch (e.kind) {
    case Entity::Kind::TemplateEntity:
        return "names a template of another kind than the use needs";
    case Entity::Kind::TemplateSpecialization:
        return "names a template specialization";
    case Entity::Kind::ClassType:
        return "names a class that is not a template";
    case Entity::Kind::Function:
        return "names a function";
    case Entity::Kind::Variable:
        return "names a variable";
    case Entity::Kind::TypedefName:
        return "names a typedef-name";
    case Entity::Kind::Enumeration:
        return "names an enumeration";
    case Entity::Kind::Enumerator:
        return "names an enumerator";
    case Entity::Kind::NamespaceEntity:
        return "names a namespace";
    case Entity::Kind::Pack:
        return "names a pack";
    default:
        break;
    }
    return "names something that is not a template";
}
} // namespace

/* the last refusal of a template-id whose template-name at t is no
   template the use wants: why lookup found nothing, or what it found */
void SemanticAnalysis::template_name_detail(
    TokenIndex t, const LookupResult &found,
    Optional<sema::Declared> named_declared)
{
    Optional<sema::Declared> named = named_declared;
    if (!found.entity) {
        name_lookup_detail(t, found);
        return;
    }
    name_unsupported_detail(t, template_name_names(entity_table[named]));
}

/* the last refusal recorded names the identifier at t: "NAME what" */
void SemanticAnalysis::name_unsupported_detail(TokenIndex t, const char *what)
{
    OwnedBuffer text;
    tokens.spelling(t, text.get());
    common::buffer_string_append(text.get(), " ");
    common::buffer_string_append(text.get(), what);
    last_unsupported_detail(text.data(), text.size());
}

AnalysisResult SemanticAnalysis::not_supported_because(SyntaxRef n,
                                                       const char *subclause,
                                                       const char *what,
                                                       CallSite where)
{
    AnalysisResult r = not_supported(n, subclause, where);
    /* (an extension's source text, which not_supported named, stays
       behind the reason) */
    const char *source = unsupported[unsupported.size() - 1].detail;
    if (*source) {
        char text[512];
        snprintf(text, sizeof text, "%s: %s", what, source);
        last_unsupported_detail(text, strlen(text));
    } else {
        last_unsupported_detail(what, strlen(what));
    }
    return r;
}

AnalysisResult SemanticAnalysis::not_supported_caused_by(
    SyntaxRef n, const char *subclause, const char *what,
    const UnsupportedConstruct &cause, CallSite where)
{
    /* before recording, which may move what cause refers to */
    char text[1024];
    snprintf(text, sizeof text, "%s: caused by [%s] %s:%u %s", what,
             cause.subclause, cause.file, static_cast<unsigned>(cause.line),
             cause.detail);
    SyntaxRef holder = cause.holder;
    AnalysisResult r = not_supported(n, subclause, where);
    last_unsupported_detail(text, strlen(text));
    unsupported[unsupported.size() - 1].holder = holder;
    return r;
}

AnalysisResult SemanticAnalysis::not_supported_since(SyntaxRef n,
                                                     const char *subclause,
                                                     const char *what,
                                                     size_t refusals_before,
                                                     CallSite where)
{
    if (unsupported.size() > refusals_before)
        return not_supported_caused_by(n, subclause, what,
                                       unsupported[refusals_before], where);
    return not_supported_because(n, subclause, what, where);
}

void SemanticAnalysis::last_unsupported_detail(const char *text, size_t size)
{
    OwnedString &detail = detail_texts.make(text, size);
    unsupported[unsupported.size() - 1].detail = detail.c_str();
}

void SemanticAnalysis::last_unsupported_held_by(
    Optional<sema::Declared> e_declared)
{
    Optional<sema::Declared> e = e_declared;
    if (!e)
        return;
    UnsupportedConstruct &u = unsupported[unsupported.size() - 1];
    u.holder = entity_table[e].holder;
    EntityDetails::HeldCause by = entity_table[e].details().held_by;
    u.follows_error = by == EntityDetails::HeldCause::IllFormed ||
                      (by == EntityDetails::HeldCause::NotParsed &&
                       u.holder.index() && only_erroneous(u.holder));
}

void SemanticAnalysis::last_unsupported_held_by_unparsed(uint32_t name)
{
    /* (held by the first unparsed declaration that may declare the name;
       a follow-on error only when each such declaration is erroneous) */
    bool held = false, all_erroneous = true;
    UnsupportedConstruct &last = unsupported[unsupported.size() - 1];
    for (const UnparsedRange &u : unparsed_declarations) {
        if (!u.node ||
            !range_may_declare(tokens, syntax_parser, u.first, u.end, name))
            continue;
        if (!held)
            last.holder = u.node;
        held = true;
        if (!u.erroneous)
            all_erroneous = false;
    }
    if (held)
        last.follows_error = all_erroneous;
}

bool SemanticAnalysis::only_erroneous(SyntaxRef n) const
{
    bool erroneous = false;
    OwnedArray<SyntaxRef> work;
    work.append(n);
    while (!work.empty()) {
        SyntaxRef next = work.back();
        work.resize(work.size() - 1);
        if (next.is(SyntaxKind::Unparsed))
            return false;
        if (next.is(SyntaxKind::Erroneous))
            erroneous = true;
        for (SyntaxElement c : next.elements())
            if (!c.is_token())
                work.append(c);
    }
    return erroneous;
}

void SemanticAnalysis::instantiation_detail(const UnsupportedConstruct &in)
{
    char text[512];
    snprintf(text, sizeof text, "instantiation refused: [%s] %s:%u %s",
             in.subclause, in.file, static_cast<unsigned>(in.line), in.detail);
    last_unsupported_detail(text, strlen(text));
    /* (a held name the specialization's analysis met) */
    unsupported[unsupported.size() - 1].holder = in.holder;
}

AnalysisResult SemanticAnalysis::not_supported_builtin(SyntaxRef n,
                                                       const char *subclause,
                                                       sema::Function called,
                                                       const char *what,
                                                       CallSite where)
{
    size_t length = 0;
    const char *spelling = tokens.files.identifiers.spelling(
        entity_table[called].name - 1, &length);
    char text[256];
    snprintf(text, sizeof text, "%.*s %s", static_cast<int>(length), spelling,
             what);
    OwnedString &detail = detail_texts.make(text, strlen(text));
    AnalysisResult r = not_supported(n, subclause, where);
    unsupported[unsupported.size() - 1].detail = detail.c_str();
    return r;
}

AnalysisResult SemanticAnalysis::ill_formed(SyntaxRef at, const char *rule,
                                            const char *subclause)
{
    return ill_formed_at_token(at.first_token(), rule, subclause);
}

AnalysisResult SemanticAnalysis::ill_formed_at_token(TokenIndex at,
                                                     const char *rule,
                                                     const char *subclause)
{
    diagnostics.issue(DiagnosticId::SemaViolation, tokens.location(at))
        << rule << subclause;
    count_error();
    return AnalysisResult::IllFormed;
}

bool SemanticAnalysis::argument_bound_type(QualifiedType t) const
{
    const struct Type *x = &type_table[t.unqualified()];
    if (x->kind == Type::Kind::LvalueReference ||
        x->kind == Type::Kind::RvalueReference)
        x = &type_table[x->operand.unqualified()];
    switch (x->kind) {
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::Function:
    case Type::Kind::PointerToMember:
        return false;
    default:
        return true;
    }
}

void SemanticAnalysis::count_error()
{
    if (substituting)
        return;
    if (argument_named)
        dependent_errors++;
    else
        independent_errors++;
}

AnalysisResult SemanticAnalysis::extension_used(DiagnosticId id, TokenIndex at,
                                                const char *argument)
{
    DiagnosticSeverity severity = diagnostics.severity_at_token(id, at.index());
    /* [impl.clang] clang's narrowing error is a substitution
       failure whatever header it is in (libc++'s variant converting
       constructor tests list-initialization from the argument) */
    /* (not when -Wno-error=narrowing made it a warning: clang goes on) */
    const bool sfinae_error = substituting &&
                              id == DiagnosticId::SemaNarrowing &&
                              severity != DiagnosticSeverity::Warning;
    if (diagnostics.system_header_suppressed(id, tokens.location(at)) &&
        !sfinae_error)
        severity = DiagnosticSeverity::Ignored;
    DiagnosticMessage &m =
        diagnostics.issue_as(id, tokens.location(at), severity);
    if (*argument)
        m << argument;
    if (sfinae_error && severity != DiagnosticSeverity::Fatal) {
        count_error();
        return AnalysisResult::IllFormed;
    }
    if (severity == DiagnosticSeverity::Error ||
        severity == DiagnosticSeverity::Fatal) {
        count_error();
        return AnalysisResult::IllFormed;
    }
    return AnalysisResult::WellFormed;
}

/* extension_used for an error after which clang goes on as if the rule had
   been met: a well-formed result, the declaration judged ill-formed when it
   ends (declaration()), its entities declared */
AnalysisResult
SemanticAnalysis::recoverable_extension_used(DiagnosticId id, TokenIndex at,
                                             const char *argument)
{
    AnalysisResult r = extension_used(id, at, argument);
    if (r == AnalysisResult::IllFormed) {
        record_recovered_error();
        return AnalysisResult::WellFormed;
    }
    return r;
}

/* [ext:clang_later_edition_features] = default and = delete before C++11
   ([dcl.fct.def.default], [dcl.fct.def.delete] are C++11's): clang's
   -Wc++11-extensions at the keyword, the function defined all the same */
void SemanticAnalysis::defaulted_or_deleted_extension(
    FunctionDefinition definition)
{
    if (!definition ||
        tokens.files.behavior.has(LanguageFeature::RvalueReferences) ||
        instantiation_depth)
        return;
    FunctionBody body = definition.function_body();
    if (body.defaulted())
        (void)recoverable_extension_used(
            DiagnosticId::SemaCxx11Extension,
            first_element(body.elements(1)).token(),
            "defaulted function definitions");
    else if (body.deleted())
        (void)recoverable_extension_used(
            DiagnosticId::SemaCxx11Extension,
            first_element(body.elements(1)).token(),
            "deleted function definitions");
}

/* [impl.clang] a member's declarator-id qualified by its own namespace:
   clang's -Wextra-qualification, naming the member */
AnalysisResult SemanticAnalysis::extra_qualification(TokenIndex id)
{
    size_t length = 0;
    const char *spelled = identifier_text(tokens.identifier(id), &length);
    std::array<char, 128> name{};
    for (size_t i = 0; i < length && i + 1 < name.size(); i++)
        name[i] = spelled[i];
    return recoverable_extension_used(DiagnosticId::SemaExtraQualification, id,
                                      name.data());
}

AnalysisResult SemanticAnalysis::recovered_error_at(TokenIndex at,
                                                    const char *rule,
                                                    const char *subclause)
{
    /* the diagnostic is issued once per rule and token (a member function's
       declarator is analysed again for its body); recovery returns
       well_formed */
    for (const RecoveredError &x : recovered_errors)
        /* (the text: the same literal in two files is two addresses unless
           the linker merges them) */
        if (x.at == at && !strcmp(x.rule, rule)) {
            record_recovered_error();
            return AnalysisResult::WellFormed;
        }
    if (recovered_errors.size() >= 64)
        recovered_errors.clear();
    recovered_errors.append(RecoveredError{.at = at, .rule = rule});
    (void)ill_formed_at_token(at, rule, subclause);
    record_recovered_error();
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::access_error(TokenIndex at, const char *rule,
                                              const char *subclause)
{
    if (!analysing || diagnostics.suppressed || substituting)
        return ill_formed_at_token(at, rule, subclause);
    return recovered_error_at(at, rule, subclause);
}

AnalysisResult SemanticAnalysis::access_error(SyntaxRef at, const char *rule,
                                              const char *subclause)
{
    return access_error(at.first_token(), rule, subclause);
}

void SemanticAnalysis::record_recovered_error()
{
    if (analysing)
        analysing->recovered = true;
}

bool SemanticAnalysis::in_system_header(TokenIndex at) const
{
    if (!diagnostics.files)
        return false;
    return diagnostics.files->in_system_header(tokens.location(at) +
                                               diagnostics.location_base);
}

bool SemanticAnalysis::in_main_file(TokenIndex at) const
{
    if (!diagnostics.files)
        return true;
    return diagnostics.files->in_main_file(tokens.location(at) +
                                           diagnostics.location_base);
}

bool SemanticAnalysis::parsed_completely(SyntaxRef n) const
{
    /* OPTIMIZATION: a tree with neither kind of node has them nowhere */
    if (!tree.count(SyntaxKind::Erroneous) && !tree.count(SyntaxKind::Unparsed))
        return true;
    /* the nodes under n, without recursion: a tree is as deep as its
       source is nested */
    OwnedArray<SyntaxRef> work;
    work.append(n);
    while (!work.empty()) {
        SyntaxRef next = work.back();
        work.resize(work.size() - 1);
        if (next.is(SyntaxKind::Erroneous, SyntaxKind::Unparsed))
            return false;
        /* [impl.clang] a member-declaration whose syntax error the parser
           reported is an invalid member clang drops: its class is analysed
           without it (class_specifier) */
        bool members = next.is(SyntaxKind::MemberSpecification);
        for (SyntaxElement c : next.elements()) {
            if (!c.is_token() && !(members && c.is(SyntaxKind::Erroneous)))
                work.append(c);
        }
    }
    return true;
}

/* whether the node is a namespace-definition ([namespace.def]) */
static bool is_namespace_definition(const SyntaxTree &tree, SyntaxRef n)
{
    SyntaxKind kind = tree[n].kind;
    return kind == SyntaxKind::NamedNamespaceDefinition ||
           kind == SyntaxKind::UnnamedNamespaceDefinition ||
           kind == SyntaxKind::NestedNamespaceDefinition;
}

AnalysisResult SemanticAnalysis::declaration(SyntaxRef n)
{
    if (tokens.files.symbol_pragmas.size() > symbol_pragmas_read ||
        !symbol_pragmas_waiting.empty()) [[unlikely]]
        apply_symbol_pragmas(tokens.symbol_pragmas_before(n.first_token()));
    AnalysedDeclaration d;
    d.node = n;
    current_declaration = n;
    size_t unsupported_before = unsupported.size();
    invalid_specialization_called = false;
    ScopedValue refusals(declaration_refusals, unsupported_before);
    size_t held_before = held_pending.size();
    size_t scopes_before = unknown_scopes_pending.size();
    Optional<AnalysedDeclaration &> outer_analysing = analysing;
    analysing = d;
    if (is_namespace_definition(tree, n)) {
        /* the declarations of its body are analysed as declarations of
           their own: one of them not parsed does not make the namespace
           so, and the definition has no record unless it is not
           well-formed itself */
        d.result = namespace_definition(n);
        if (d.result == AnalysisResult::WellFormed && !d.recovered) {
            analysing = outer_analysing;
            return d.result;
        }
    } else if (tree[n].kind == SyntaxKind::LinkageSpecification) {
        /* [dcl.link]: a linkage-specification is no scope of its own, its
           declarations are the enclosing scope's: one of them not parsed
           does not stop the others (linkage_specification() checks each) */
        d.result = linkage_specification(n);
    } else if (!parsed_completely(n)) {
        d.result = AnalysisResult::NotParsed;
        /* [temp.res]/6, [impl.clang]: an error clang reports in the template's
           definition makes it ill-formed, whatever the parser kept */
        if (unparsed_template_checks(n))
            d.result = AnalysisResult::IllFormed;
        /* what it declares is not known (a name it declares is no name
           "no scope has") */
        declaration_not_parsed_seen = true;
        unparsed_declarations.append({.first = n.first_token(),
                                      .end = n.end_token(),
                                      .scope = current_scope,
                                      .erroneous = only_erroneous(n),
                                      .node = n});
    } else
        d.result = declaration_by_kind(n);
    analysing = outer_analysing;
    /* a recovered error: ill-formed, what it declares declared all the
       same (hold_names does not run) */
    bool declares = d.recovered && d.result == AnalysisResult::WellFormed;
    if (declares)
        d.result = AnalysisResult::IllFormed;
    /* [temp.expl.spec]/1: an explicit specialization declares no name of
       its own, it specializes the template's: one that is ill-formed (and
       refused nowhere) leaves the template's names as they are */
    if (d.result == AnalysisResult::IllFormed &&
        unsupported.size() == unsupported_before &&
        (tree[n].kind == SyntaxKind::ExplicitSpecialization ||
         tree[n].kind == SyntaxKind::ExplicitInstantiation ||
         d.specialization_without_head))
        declares = true;
    bool refused_use =
        d.refused_instantiation && d.result == AnalysisResult::WellFormed;
    if (refused_use)
        d.result = AnalysisResult::Unsupported;
    /* [impl.clang] a declaration refused only for names that declarations
       in error hold: a follow-on of their errors, which clang does not
       report (an invalid declaration's uses are silent); ill-formed, the
       translation unit has its error already */
    if (d.result == AnalysisResult::Unsupported && !refused_use &&
        diagnostics.error_count && unsupported.size() > unsupported_before) {
        bool follows = true;
        for (size_t i = unsupported_before; i < unsupported.size() && follows;
             i++)
            follows = unsupported[i].follows_error;
        if (follows) {
            unsupported.resize(unsupported_before);
            d.result = AnalysisResult::IllFormed;
        }
    }
    if (d.result == AnalysisResult::Unsupported)
        d.first_unsupported = static_cast<uint32_t>(unsupported_before);
    if (d.result == AnalysisResult::Unsupported &&
        (tree[n].kind == SyntaxKind::FunctionDefinition ||
         tree[n].kind == SyntaxKind::TemplateDeclaration))
        definition_refused_seen = true;
    if (refused_use)
        d.first_unsupported = d.refused_at;
    d.has_unsupported = unsupported.size() > unsupported_before;
    /* (a linkage-specification holds the names of its own declarations) */
    /* (nor one only a specialization it required was refused in: its own
       analysis declared what it declares) */
    /* (nor one only erroneous that is not parsed: a use of what it may
       declare is a follow-on anyway, and a later declaration declares it) */
    if (d.result != AnalysisResult::WellFormed && !declares && !refused_use &&
        !(d.result == AnalysisResult::NotParsed && only_erroneous(n)) &&
        tree[n].kind != SyntaxKind::LinkageSpecification) {
        /* [basic.scope.declarative]: a function redeclared ill-formed is
           still the function its first declaration declared */
        hold_ill_formed = d.result == AnalysisResult::IllFormed &&
                          !d.has_unsupported &&
                          tree[n].kind != SyntaxKind::FunctionDefinition;
        hold_names(n);
        hold_ill_formed = false;
    }
    /* the names a template-declaration held while it was refused say why */
    EntityDetails::HeldCause cause = EntityDetails::HeldCause::Refused;
    if (!d.has_unsupported && d.result == AnalysisResult::IllFormed)
        cause = EntityDetails::HeldCause::IllFormed;
    else if (!d.has_unsupported && d.result == AnalysisResult::NotParsed)
        cause = EntityDetails::HeldCause::NotParsed;
    for (size_t i = held_before; i < held_pending.size(); i++) {
        Entity &held = entity_table[held_pending[i]];
        if (d.has_unsupported && !held.details().held_because[0])
            entity_table.set(held, &EntityDetails::held_because,
                             unsupported[unsupported_before].subclause);
        else if (!d.has_unsupported &&
                 (!held.details().held_because[0] ||
                  cause != EntityDetails::HeldCause::Refused))
            /* (a refusal noted while the declaration was analysed and then
               dropped as a follow-on of its error leaves the cause the
               declaration's) */
            entity_table.set(held, &EntityDetails::held_by, cause);
        /* (a well-formed declaration that holds a name, a definition of a
           class template whose first declaration was refused, keeps the
           holder that declaration was; it is the holder when there is no
           other, a deduction guide) */
        if (d.result != AnalysisResult::WellFormed || !held.holder)
            held.holder = n;
    }
    held_pending.resize(held_before);
    for (size_t i = scopes_before; i < unknown_scopes_pending.size(); i++) {
        Entity &scope = entity_table[unknown_scopes_pending[i]];
        if (d.has_unsupported && !scope.details().unknown_because[0])
            entity_table.set(scope, &EntityDetails::unknown_because,
                             unsupported[unsupported_before].subclause);
        else if (!d.has_unsupported && !scope.details().unknown_because[0])
            entity_table.set(scope, &EntityDetails::unknown_by, cause);
    }
    unknown_scopes_pending.resize(scopes_before);
    declarations.append(d);
    return d.result;
}

AnalysisResult SemanticAnalysis::declaration_by_kind(SyntaxRef n)
{
    /* (a node the grammar does not place among declarations, (unparsed)
       or an extension's, goes to the default case) */
    return Declaration(n).visit(Overloaded{
        [&](FunctionDefinition f) {
            /* [dcl.fct]/18: an abbreviated function template */
            if (abbreviated_function(f) && !out_of_class_member(f)) {
                /* [temp.mem]/1: a member of a class that is no template
                   defined outside it (int S::m(auto) {...}) */
                if (SyntaxRef nested = out_of_class_nested(f))
                    if (Optional<sema::Class> c = plain_class_nominated(nested))
                        return define_plain_member_template(f, f, c.value());
                return function_template_definition(f, f);
            }
            /* (a declaration of the translation unit's own, not a
               template's specialization or member) */
            function_definition_postponable = true;
            return function_definition(f);
        },
        [&](TemplateDeclaration t) { return template_declaration(t); },
        [&](SimpleDeclaration d) {
            /* [dcl.fct]/22: an abbreviated function template's declaration
               (void f(auto);) */
            if (abbreviated_function(d) && !out_of_class_member(d))
                return function_template_definition(d, d);
            return simple_declaration(d);
        },
        [&](AliasDeclaration a) { return alias_declaration(a); },
        [&](StaticAssertDeclaration a) { return static_assert_declaration(a); },
        [&](EmptyDeclaration e) { return empty_declaration(e); },
        [&](AsmDeclaration a) { return asm_declaration(a); },
        [&](ExplicitSpecialization s) { return explicit_specialization(s); },
        [&](ExplicitInstantiation i) { return explicit_instantiation(i); },
        [&](DeductionGuide g) { return plain_deduction_guide(g); },
        [&](LinkageSpecification l) { return linkage_specification(l); },
        [&](NamespaceDefinition d) {
            /* in a linkage-specification */
            return namespace_definition(d);
        },
        [&](UsingDirective u) { return using_directive(u); },
        [&](NamespaceAliasDefinition a) {
            return namespace_alias_definition(a);
        },
        [&](UsingDeclaration u) {
            /* [namespace.udecl]/8: in the body of a function defined in a
               class (a friend's: LLVM's CachedHashString swap with using
               std::swap) a block-scope using-declaration, not a member's */
            if (!defining_class || !at_block_scope())
                return using_declaration(u);
            Optional<sema::Class> saved = defining_class;
            defining_class = {};
            AnalysisResult r = using_declaration(u);
            defining_class = saved;
            return r;
        },
        [&](UsingEnumDeclaration u) {
            return using_enum_declaration(u, current_scope);
        },
        [&](OpaqueEnumDeclaration e) {
            TypeIndex type = 0;
            return enum_specifier(e, type);
        },
        [&](GnuExtensionDeclaration e) {
            /* [ext:gnu_extension_keyword]: __extension__ changes no
                   meaning */
            return declaration_by_kind(first_element(e.elements(1)));
        },
        [&](Declaration d) {
            /* [dcl.pre]/4: "An attribute-declaration has no effect" unless
               an attribute says otherwise: the ones that change nothing
               vcc generates, and those clang does not know (it ignores them,
               [dcl.attr.grammar]/6), are passed over [impl.clang] */
            SyntaxRef r = d;
            if (r.is(SyntaxKind::AttributeDeclaration)) {
                bool ignored = true;
                for (SyntaxElement c : r.elements())
                    if (!c.is_token() && !attributes_without_effect(c))
                        ignored = false;
                if (ignored)
                    return AnalysisResult::WellFormed;
            }
            /* [module.interface]/1: "An export-declaration shall ...
               appear in the purview of a module interface unit": a
               translation unit with no module-declaration has none */
            if (r.is(SyntaxKind::ExportDeclaration))
                return export_declaration(r);
            return not_supported_because(
                d, syntax_kind_subclause(d.kind()),
                "a declaration of a kind that is not analysed");
        }});
}

/*
 * [module.interface]/1: export-declaration: export name-declaration |
 * export { declaration-seq_opt } | export-import.  "An export-declaration
 * shall inhabit a namespace scope and appear in the purview of a module
 * interface unit"; not "directly or indirectly within an unnamed namespace";
 * /3 (P2615R1): an exported declaration that is not a namespace-definition
 * "shall not declare a name with internal linkage"; /6: a redeclaration is
 * exported only if its entity was.  Each declaration it holds is otherwise
 * analysed as one that is not exported.
 */
AnalysisResult SemanticAnalysis::export_declaration(SyntaxRef d)
{
    if (!module_keyword_seen() || !module_interface_found ||
        d.first_token() < module_interface_at ||
        (module_private_found && module_private_at < d.first_token()))
        return ill_formed(d,
                          "an export-declaration shall appear in the "
                          "purview of a module interface unit",
                          "module.interface");
    if (exporting)
        return ill_formed(d,
                          "an export-declaration shall not appear within "
                          "another export-declaration",
                          "module.interface");
    for (sema::Scope s = current_scope; !s.is_global(); s = s.parent())
        if (is_namespace(declared_or_none(s)) && !entity_table[s].name)
            return ill_formed(d,
                              "an export-declaration shall not appear "
                              "within an unnamed namespace",
                              "module.interface");
    OwnedArray<SyntaxRef> held;
    for (SyntaxElement c : d.elements(1)) {
        if (c.is_token())
            continue;
        if (c.is(SyntaxKind::DeclarationSeq)) {
            for (SyntaxElement inner : c.elements())
                if (!inner.is_token())
                    held.append(SyntaxRef(inner.index()));
            continue;
        }
        held.append(SyntaxRef(c.index()));
    }
    AnalysisResult result = AnalysisResult::WellFormed;
    for (SyntaxRef inner : held) {
        if (inner.is(SyntaxKind::UnnamedNamespaceDefinition))
            return ill_formed(inner,
                              "an unnamed namespace shall not be exported",
                              "module.interface");
        if (inner.is(SyntaxKind::UsingDeclaration,
                     SyntaxKind::ExportDeclaration,
                     SyntaxKind::ModuleImportDeclaration))
            return not_supported_because(
                inner, "module.interface",
                "an exported using-declaration or import");
        /* the head of the declaration, before its body, initializer,
           parameters or base-clause: static there is internal linkage
           ([basic.link]/3.1); a qualified name or a name the scope already
           declares is a redeclaration (/6) or a member's, not followed */
        bool redeclares = false, internal = false;
        unsigned angle = 0, nested = 0;
        for (TokenIndex t = inner.first_token(); t < inner.end_token(); t++) {
            const Token &k = tokens[t];
            if (k.kind == TokenKind::OperatorOrPunctuator) {
                PreprocessingOpOrPunc op =
                    preprocessing_op_or_punc_primary(k.op_or_punc);
                if (op == PreprocessingOpOrPunc::Less)
                    angle++;
                else if (op == PreprocessingOpOrPunc::Greater && angle)
                    angle--;
                else if (angle &&
                         (op == PreprocessingOpOrPunc::LeftBrace ||
                          op == PreprocessingOpOrPunc::LeftParenthesis ||
                          op == PreprocessingOpOrPunc::LeftBracket))
                    nested++;
                else if (angle && nested &&
                         (op == PreprocessingOpOrPunc::RightBrace ||
                          op == PreprocessingOpOrPunc::RightParenthesis ||
                          op == PreprocessingOpOrPunc::RightBracket))
                    nested--;
                else if (op == PreprocessingOpOrPunc::ColonColon)
                    redeclares = true;
                else if (!angle &&
                         (op == PreprocessingOpOrPunc::LeftBrace ||
                          op == PreprocessingOpOrPunc::Equal ||
                          op == PreprocessingOpOrPunc::LeftParenthesis ||
                          op == PreprocessingOpOrPunc::Colon ||
                          op == PreprocessingOpOrPunc::Semicolon))
                    break;
                continue;
            }
            if (syntax_parser.keyword_of(k) == StandardKeyword::Static &&
                !nested)
                internal = true;
            if (k.kind == TokenKind::Identifier && !angle &&
                entity_table.find(current_scope, tokens.identifier(t)))
                redeclares = true;
        }
        if (internal)
            return ill_formed(inner,
                              "an exported declaration shall not declare a "
                              "name with internal linkage",
                              "module.interface");
        if (redeclares)
            return not_supported_because(
                inner, "module.interface",
                "an exported declaration of a qualified or already declared "
                "name");
        ScopedValue<bool> inside(exporting, true);
        result = worse(result, declaration(inner));
    }
    return result;
}

/* whether a module keyword (phase 4's, [lex.pptoken]/1) is among the
   translation unit's tokens: without one it is no module unit; with export
   before it, an interface unit's (module_interface_found) */
bool SemanticAnalysis::module_keyword_seen()
{
    if (module_keyword_scanned)
        return module_keyword_found;
    module_keyword_scanned = true;
    /* (the preprocessor's module keyword is spelled
       __preprocessed_module) */
    const char *spelled = "__preprocessed_module";
    const uint32_t name = tokens.files.identifiers.intern(
                              spelled, static_cast<uint32_t>(strlen(spelled))) +
                          1;
    for (TokenIndex t = {}; !tokens.at_end(t); t++)
        if (tokens[t].preprocessing_kind ==
                PreprocessingTokenKind::ModuleKeyword ||
            (tokens[t].kind == TokenKind::Identifier &&
             tokens.identifier(t) == name))
            module_keyword_found = true;
    bool after_export = false;
    for (TokenIndex t = {}; !tokens.at_end(t); t++) {
        if (after_export && tokens[t].kind == TokenKind::Identifier &&
            tokens.identifier(t) == name) {
            module_interface_found = true;
            module_interface_at = t;
        }
        /* module :private; */
        if (tokens[t].kind == TokenKind::Identifier &&
            tokens.identifier(t) == name && !module_private_found) {
            TokenIndex colon = t, word = t;
            colon++;
            word++;
            word++;
            if (!tokens.at_end(word) &&
                tokens[colon].kind == TokenKind::OperatorOrPunctuator &&
                preprocessing_op_or_punc_primary(tokens[colon].op_or_punc) ==
                    PreprocessingOpOrPunc::Colon &&
                syntax_parser.keyword_of(tokens[word]) ==
                    StandardKeyword::Private) {
                module_private_found = true;
                module_private_at = t;
            }
        }
        after_export =
            syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Export;
    }
    return module_keyword_found;
}

/* [dcl.typedef] the typedef-names a translation unit starts with */
void SemanticAnalysis::begin_translation_unit()
{
    /* [impl.clang] a typedef-name every translation unit starts with
       (the parser's names know it too) */
    {
        static constexpr char name[] = "__builtin_va_list";
        uint32_t id =
            tokens.files.identifiers.intern(name, sizeof name - 1) + 1;
        TypeIndex va_list =
            type_table.fundamental(FundamentalType::BuiltinVaList);
        if (tokens.files.behavior.microsoft_abi) {
            /* [impl.clang] the Microsoft x64 ABI: char *, the type
               <vadefs.h> gives va_list too */
            va_list = type_table.pointer_to(QualifiedType::make(
                type_table.fundamental(FundamentalType::Char), cv_none));
        } else if (tokens.files.behavior.va_list_is_array) {
            /* x86-64 System V: struct __va_list_tag[1] */
            QualifiedType tag = QualifiedType::make(
                type_table.fundamental(FundamentalType::BuiltinVaListTag),
                cv_none);
            va_list = type_table.array_of(tag, 1);
        }
        make_typedef_name(global_scope(), id,
                          QualifiedType::make(va_list, cv_none));
    }
    /* [impl.clang] __int128_t and __uint128_t, as the parser's names */
    static const struct {
        const char *name;
        FundamentalType type;
    } int128_names[] = {
        {.name = "__int128_t", .type = FundamentalType::Int128},
        {.name = "__uint128_t", .type = FundamentalType::UnsignedInt128}};
    for (const auto &t : int128_names) {
        uint32_t id =
            tokens.files.identifiers.intern(t.name, strlen(t.name)) + 1;
        make_typedef_name(
            global_scope(), id,
            QualifiedType::make(type_table.fundamental(t.type), cv_none));
    }
}

void SemanticAnalysis::analyse_declarations(const NodeIndex *first,
                                            size_t count)
{
    /* each declaration records its own result (analysed_declaration) */
    for (const auto &entry : common::vspan(first, count))
        (void)declaration(SyntaxRef(entry));
}

void SemanticAnalysis::note_late_undeclared_call(
    TokenIndex at, uint32_t name, const OwnedArray<sema::Scope> &spaces)
{
    for (const LateUndeclaredCall &c : late_undeclared_calls)
        if (c.at == at)
            return;
    LateUndeclaredCall c;
    c.at = at;
    c.name = name;
    c.first_space = late_undeclared_spaces.size();
    c.space_count = spaces.size();
    for (sema::Scope s : spaces)
        late_undeclared_spaces.append(s);
    late_undeclared_calls.append(c);
}

/*
 * [temp.dep.candidate]/1, [temp.res]/8: "If every valid specialization of
 * a template ... would be ill-formed" and a dependent call's candidates:
 * the declarations argument-dependent lookup finds from the point of
 * instantiation (the end of the translation unit for what the notes
 * recorded).  A name no associated namespace declares by then is
 * undeclared: the template's definition and the declaration that
 * instantiated it are ill-formed.
 */
void SemanticAnalysis::check_late_undeclared_calls()
{
    for (const LateUndeclaredCall &c : late_undeclared_calls) {
        /* (a declaration kept as tokens may declare it) */
        bool in_unparsed = false;
        for (const AnalysedDeclaration &d : declarations) {
            if (d.result != AnalysisResult::NotParsed)
                continue;
            for (TokenIndex i = d.node.first_token();
                 i < d.node.end_token() && !in_unparsed; i++)
                in_unparsed = tokens[i].kind == TokenKind::Identifier &&
                              tokens.identifier(i) == c.name;
        }
        if (in_unparsed)
            continue;
        bool found = false;
        for (uint32_t i = 0; i < c.space_count && !found; i++)
            found = late_undeclared_spaces[c.first_space + i]
                        .find(c.name, LookupFilter::Any)
                        .has_value();
        if (found)
            continue;
        (void)ill_formed_at_token(c.at, "use of an undeclared identifier",
                                  "basic.lookup.unqual");
        for (AnalysedDeclaration &d : declarations) {
            bool contains =
                d.node.first_token() <= c.at && c.at < d.node.end_token();
            /* (and an explicit instantiation that took the call's refusal
               as its verdict, instantiate_pending: the declaration clang's
               note "in instantiation of" names) */
            if (!contains && d.result == AnalysisResult::Unsupported) {
                const UnsupportedConstruct &u =
                    unsupported[d.first_unsupported];
                contains =
                    tree[d.node].kind == SyntaxKind::ExplicitInstantiation &&
                    !strcmp(u.subclause, "basic.lookup.unqual") &&
                    u.node.first_token() <= c.at && c.at < u.node.end_token();
            }
            if (contains && d.result != AnalysisResult::IllFormed)
                d.result = AnalysisResult::IllFormed;
        }
    }
}

void SemanticAnalysis::end_translation_unit()
{
    finishing = true;
    apply_symbol_pragmas(tokens.files.symbol_pragmas.size());
    for (const SymbolPragma &p : symbol_pragmas_waiting) {
        if (!p.weak)
            continue;
        /* (of "weak name = other", other) */
        uint32_t undeclared = p.name;
        if (p.other)
            undeclared = p.other;
        size_t length = 0;
        const char *name =
            tokens.files.identifiers.spelling(undeclared - 1, &length);
        diagnostics.issue(DiagnosticId::WeakIdentifierUndeclared, p.at)
            .text(name, length);
    }
    instantiate_pending();
    check_late_undeclared_calls();
    report_lambda_escapes();
    for (const UndefinedExplicitInstantiation &u :
         undefined_explicit_instantiations)
        if (!function_templates[u.pattern].definition) {
            static_cast<void>(ill_formed(u.node,
                                         "an explicit instantiation of a "
                                         "function template not defined in "
                                         "the translation unit",
                                         "temp.explicit"));
            use_ill_formed(u.node);
        }
    for (const UndefinedExplicitMember &u : undefined_explicit_members)
        if (!member_definition_written(u.name, template_name_of(u.pattern))) {
            const char *rule = "explicit instantiation of an undefined "
                               "member function";
            if (u.variable)
                rule = "explicit instantiation of an undefined static data "
                       "member";
            static_cast<void>(ill_formed(u.node, rule, "temp.explicit"));
            use_ill_formed(u.node);
        }
}

void SemanticAnalysis::translation_unit()
{
    begin_translation_unit();
    OwnedArray<NodeIndex> all;
    tree.declarations(&all);
    analyse_declarations(all.data(), all.size());
    end_translation_unit();
}

} // namespace cplusplus
