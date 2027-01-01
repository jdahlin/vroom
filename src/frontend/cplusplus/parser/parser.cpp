/*
 * parser.cpp: what the parser of every clause uses: the tokens, how a
 * function builds its node, tentative parsing, and the scaffolding for the
 * parts of the grammar that are not written yet (doc/PLAN-cxx-parse.md).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {
#include "../lexer/keyword.h"
#include "ext/extension-keywords.h"

namespace cplusplus
{

namespace
{

/* the entry of the lexer's keyword table (lexer/keyword.h) spelled so, -1 if
   none: found at compile time */
consteval int keyword_entry(std::string_view spelling)
{
    for (size_t i = 0; i < keyword_descriptions.size(); i++)
        if (keyword_descriptions[i].spelling == spelling)
            return static_cast<int>(i);
    return -1;
}

/* the entries of rows' spellings, in the rows' order */
template <typename Row, size_t N>
consteval std::array<int, N> keyword_entries(const std::array<Row, N> &rows)
{
    std::array<int, N> entries = {};
    for (size_t k = 0; k < N; k++)
        entries[k] = keyword_entry(rows[k].spelling);
    return entries;
}

} // namespace

Parser::Parser(TokenStream &tokens, SyntaxTree &tree, DeclaredNames &names,
               DiagnosticConsumer &diagnostics)
    : tokens(tokens), tree(tree), names(names), diagnostics(diagnostics)
{
    names.dependent_bases_last = tokens.files.behavior.microsoft_compatibility;
    /* each entry of the lexer's keyword table as the standard's keyword it
       is (standard_keywords), or an extension's, when the extension is on
       (ext/extension-keywords.h) */
    /* the standard's rows whatever the extensions, found at compile time;
       a later row of the same spelling wins, as the rows' order says */
    static constexpr auto standard_kinds = [] {
        std::array<StandardKeyword, keyword_descriptions.size()> kinds = {};
        for (StandardKeyword &k : kinds)
            k = StandardKeyword::Extension;
        for (const StandardKeywordDescription &n : standard_keywords)
            if (int i = keyword_entry(n.spelling); i >= 0)
                kinds[static_cast<size_t>(i)] = n.keyword;
        return kinds;
    }();
    static constexpr auto alternate_entries =
        keyword_entries(alternate_keywords);
    static constexpr auto own_entries = keyword_entries(extension_keywords);
    const ImplementationDefinedBehavior &behavior = tokens.files.behavior;
    size_t size = standard_kinds.size();
    keyword_kinds.resize(size);
    extension_kinds.resize(size);
    for (size_t i = 0; i < size; i++) {
        keyword_kinds[i] = standard_kinds[i];
        extension_kinds[i] = ExtensionKeyword::None;
    }
    /* ... and the rows of the extensions that are on */
    for (size_t k = 0; k < alternate_keywords.size(); k++)
        if (alternate_entries[k] >= 0 &&
            behavior.has(alternate_keywords[k].from))
            keyword_kinds[static_cast<size_t>(alternate_entries[k])] =
                alternate_keywords[k].keyword;
    for (size_t k = 0; k < extension_keywords.size(); k++)
        if (own_entries[k] >= 0 && behavior.has(extension_keywords[k].from))
            extension_kinds[static_cast<size_t>(own_entries[k])] =
                extension_keywords[k].keyword;
    /* [ext:clang_type_trait_names]: the token stream makes a trait's
       keyword an identifier when no '(' follows */
    if (behavior.has(Extension::ClangTypeTraitNames)) {
        tokens.revertible_keywords.resize(size);
        for (size_t i = 0; i < size; i++)
            tokens.revertible_keywords[i] =
                extension_kinds[i] == ExtensionKeyword::TypeTrait ||
                extension_kinds[i] == ExtensionKeyword::TypeTransformation;
    }
    /* [impl.clang] a typedef-name every translation unit starts with, as
       clang's predeclared builtin type: <stdarg.h> declares va_list with
       it (the token stream's identifiers are the preprocessor's plus 1) */
    static constexpr std::string_view va_list_name = "__builtin_va_list";
    /* (each imported module unit's text starts with them too) */
    DeclaredNames::ReadModule own = names.reading();
    names.read({.module = own.module, .exporting = true});
    names.declare_in(DeclaredNames::global_namespace,
                     tokens.files.identifiers.intern(va_list_name.data(),
                                                     va_list_name.size()) +
                         1,
                     NameKind::TypeName);
    /* [impl.clang] clang's predeclared typedef-names of __int128 and
       unsigned __int128 (<mach/arm/_structs.h> uses __uint128_t) */
    static const auto int128_names =
        std::to_array<const char *const>({"__int128_t", "__uint128_t"});
    for (const char *name : int128_names)
        names.declare_in(DeclaredNames::global_namespace,
                         tokens.files.identifiers.intern(name, strlen(name)) +
                             1,
                         NameKind::TypeName);
    /* ... and WebAssembly's reference type */
    if (behavior.wasm)
        names.declare_in(DeclaredNames::global_namespace,
                         tokens.files.identifiers.intern("__externref_t", 13) +
                             1,
                         NameKind::TypeName);
    /* ... and the vectors of Arm's scalable extension */
    if (!behavior.x86_64 && !behavior.wasm)
        for (auto which = static_cast<size_t>(FundamentalType::SveInt8);
             which <= static_cast<size_t>(FundamentalType::SveUint8x2);
             which++) {
            const char *name = fundamental_types[which].spelling;
            names.declare_in(
                DeclaredNames::global_namespace,
                tokens.files.identifiers.intern(name, strlen(name)) + 1,
                NameKind::TypeName);
        }
    /* ... and of -fms-compatibility, as MSVC's */
    if (behavior.microsoft_compatibility)
        names.declare_in(DeclaredNames::global_namespace,
                         tokens.files.identifiers.intern("size_t", 6) + 1,
                         NameKind::TypeName);
    /* [ext:clang_objective_c] ... and Objective-C's */
    if (behavior.has(Extension::ClangObjectiveC))
        for (const char *name :
             std::to_array<const char *const>({"id", "Class", "SEL"}))
            names.declare_in(
                DeclaredNames::global_namespace,
                tokens.files.identifiers.intern(name, strlen(name)) + 1,
                NameKind::TypeName);
    /* [ext:clang_builtin_templates] clang's predeclared templates
       (libc++'s common_type derives from the first, tuple_element uses the
       second, integer_sequence the third; V8's unions the fourth) */
    static const auto builtin_templates = std::to_array<const char *const>(
        {"__builtin_common_type", "__type_pack_element", "__make_integer_seq",
         "__builtin_dedup_pack"});
    for (const char *name : builtin_templates)
        names.declare_in(DeclaredNames::global_namespace,
                         tokens.files.identifiers.intern(name, strlen(name)) +
                             1,
                         NameKind::TemplateName);
    names.read(own);
}

bool Parser::later_edition_extension(LanguageFeature feature, TokenIndex at)
{
    if (tokens.files.behavior.has(feature) || at < extension_diagnosed_at ||
        (at == extension_diagnosed_at && at != TokenIndex{}))
        return false;
    extension_diagnosed_at = at;
    return true;
}

/* whether the current token is an extension's keyword that only an
   expression begins ([ext:gnu_offsetof], [ext:gnu_va_arg], the clang
   builtins and type traits as expressions): no decl-specifier is one */
bool Parser::at_expression_extension_keyword()
{
    switch (extension_keyword_of(peek())) {
    case ExtensionKeyword::Extension: /* (no parameter begins with it) */
    case ExtensionKeyword::Real:
    case ExtensionKeyword::Imag:
    case ExtensionKeyword::TypeTrait:
    case ExtensionKeyword::Offsetof:
    case ExtensionKeyword::VaArg:
    case ExtensionKeyword::BitCast:
    case ExtensionKeyword::Convertvector:
    case ExtensionKeyword::GenericSelection:
    case ExtensionKeyword::Datasizeof:
    case ExtensionKeyword::SourceLocation:
    case ExtensionKeyword::SourceLocationValue:
    case ExtensionKeyword::PredefinedName:
    case ExtensionKeyword::Uuidof:
        return true;
    default:
        return false;
    }
}

bool Parser::accept(PreprocessingOpOrPunc op)
{
    if (!at(op))
        return false;
    add_token();
    return true;
}

bool Parser::accept(ExtensionKeyword k)
{
    if (!at(k))
        return false;
    add_token();
    return true;
}

bool Parser::accept(StandardKeyword k)
{
    if (!at(k))
        return false;
    add_token();
    return true;
}

NodeIndex Parser::expected(const char *what, const char *subclause)
{
    if (!failure.failed) {
        failure.failed = true;
        failure.at = position;
        failure.expected = what;
        failure.subclause = subclause;
    }
    return 0;
}

NodeIndex Parser::violates(const char *rule, const char *subclause,
                           TokenIndex at)
{
    if (!failure.failed) {
        failure.failed = true;
        failure.at = at;
        failure.expected = rule;
        failure.subclause = subclause;
        failure.id = DiagnosticId::ParseViolation;
    }
    return 0;
}

void Parser::report(const FailureState &failed, TokenIndex at)
{
    /* a number that is none says why itself */
    if (at == failed.at && tokens.diagnose_number(at))
        return;
    diagnostics.issue(failed.id, tokens.location(at))
        << failed.expected << failed.subclause;
}

/* [impl.clang]: "no template named 'B' in namespace 'N'" at the name, of
   N::B with N a namespace of the innermost scopes */
NodeIndex Parser::no_template_named(TokenIndex first, uint32_t length)
{
    TokenIndex name = first + length - 1;
    bool of_namespace = length == 3 &&
                        tokens[first].kind == TokenKind::Identifier &&
                        names.lookup_unqualified(tokens.identifier(first)) ==
                            NameKind::NamespaceName;
    if (failure.failed || !of_namespace)
        return violates("a declarator after a type-name that names no template",
                        "temp.names", first + length);
    unnamed_template.clear();
    common::Buffer *text = unnamed_template.get();
    buffer_string_append(text, "no template named '");
    tokens.spelling(name, text);
    buffer_string_append(text, "' in namespace '");
    tokens.spelling(first, text);
    buffer_append(text, "'", 2);
    return violates(unnamed_template.data(), "temp.names", name);
}

void Parser::violation(const char *rule, const char *subclause, TokenIndex at)
{
    diagnostics.issue(DiagnosticId::ParseViolation, tokens.location(at))
        << rule << subclause;
}

NodeIndex Parser::violates_whatever_the_names(const char *rule,
                                              const char *subclause,
                                              TokenIndex at)
{
    if (!failure.failed)
        failure.whatever_the_names = true;
    return violates(rule, subclause, at);
}

NodeIndex Parser::auto_type_misplaced(TokenIndex at)
{
    return violates_whatever_the_names("__auto_type only as the type of a "
                                       "variable",
                                       "ext.gnu", at);
}

/* [temp.names]/4: a dependent name before a '<' names a template only with
   the keyword template; whether the '<' here starts a
   template-argument-list whatever the name is: its first argument is
   certainly a type ([impl.clang] sema says that the keyword is missing) */
bool Parser::type_argument_follows()
{
    bool type = at(PreprocessingOpOrPunc::Greater, 1);
    bool certainly = type;
    if (peek(1).kind == TokenKind::Identifier) {
        NameKind kind =
            names.lookup_unqualified(tokens.identifier(position + 1));
        type = kind == NameKind::TypeName;
    } else {
        StandardKeyword k = keyword_of(peek(1));
        if (k == StandardKeyword::Const || k == StandardKeyword::Volatile ||
            k == StandardKeyword::Class || k == StandardKeyword::Struct ||
            k == StandardKeyword::Union || k == StandardKeyword::Enum)
            certainly = true;
        type = type || is_simple_type_keyword(k);
    }
    if (!certainly && (!type || at(PreprocessingOpOrPunc::LeftParenthesis, 2) ||
                       at(PreprocessingOpOrPunc::LeftBrace, 2) ||
                       at(PreprocessingOpOrPunc::ColonColon, 2)))
        return false;
    /* (the scan to its end last: `a.n < b` is common) */
    unsigned end = angle_group_end(0);
    return end && !at(PreprocessingOpOrPunc::ColonColon, end);
}

/*
 * [basic.lookup.unqual]/1: unqualified lookup of name finds no declaration,
 * and the parser knows every declaration lookup could find: no declaration
 * so far was kept as tokens (it may declare the name), the members of a
 * class are not being collected (a later member may declare it), the
 * lookup is not the parser's partial one after a qualified declarator-id
 * (lookup_in_member_scope), the name is not in a member of a class
 * template (a dependent base class may declare it, [temp.dep]/3) nor,
 * unless in_template, in any template (analysis does not bind the
 * non-dependent names of a template's body yet), not declared only by a friend declaration, not a
 * builtin the compiler declares at its first use.  A type-name of a decl-specifier (type_name)
 * is looked up where it is, in a template too: unqualified lookup does not
 * examine a dependent base class ([temp.dep]/3), and a member declaration
 * is no complete-class context ([class.mem]/6), so a member declared later
 * is not found either ([basic.scope.class]/2 in C++98).
 */
bool Parser::undeclared_for_certain(uint32_t name, bool in_template,
                                    bool type_name)
{
    /* (the scan of the tree's unparsed declarations last: it costs a
       pass over their tokens) */
    if ((!type_name && collecting_members && !deferring) ||
        lookup_in_member_scope ||
        (!type_name && names.within_class_template_member()) ||
        (!type_name && !in_template && names.within_template()) ||
        names_compiler_builtin(name) ||
        (tree.count(SyntaxKind::Unparsed) && !deferring &&
         unparsed_may_declare(name)))
        return false;
    for (uint32_t declared : friend_names)
        if (declared == name)
            return false;
    ScopeIndex found = {};
    bool dependent = false;
    return names.lookup_unqualified(name, found, dependent) ==
           NameKind::NotDeclared;
}

/* [temp.names]/2: whether unqualified lookup finds nothing for `name`, before
   a <.  [temp.dep]/4: "In the definition of a class or class template, the
   scope of a dependent base class ([temp.dep.type]) is not examined during
   unqualified name lookup" */
bool Parser::undeclared_before_less(uint32_t name)
{
    return undeclared_for_certain(name, true) ||
           (names.within_class_template_member() &&
            (!collecting_members || deferring) &&
            undeclared_for_certain(name, true, true));
}

bool Parser::names_dependent_base_member(uint32_t name)
{
    return tokens.files.behavior.microsoft_compatibility &&
           names.within_class_template_member() &&
           undeclared_for_certain(name, true, true);
}

/* [temp.res]/5: where only a type can stand, a qualified name of no known
   declaration is a type's without typename.  Outside a template nothing is
   dependent, and it needs none in any edition: a member of a base class that
   is a template's argument, which analysis finds */
bool Parser::typename_implied() const
{
    return tokens.files.behavior.has(LanguageFeature::ImplicitTypename) ||
           !names.within_template();
}

/* the reserved identifiers ([lex.name]/3) the implementations use for their
   extensions: __attribute__, __builtin_va_list */
bool Parser::is_reserved(TokenIndex identifier) const
{
    OwnedBuffer spelling;
    tokens.spelling(identifier, spelling.get());
    const char *s = spelling.data();
    return spelling.size() >= 2 && s[0] == '_' &&
           (s[1] == '_' || (s[1] >= 'A' && s[1] <= 'Z'));
}

// TODO: #2022 looks through every declaration kept as tokens for each
// undeclared name
bool Parser::unparsed_may_declare(uint32_t name) const
{
    /* (a few, as an erroneous translation unit has: each is looked
       through) */
    if (tree.count(SyntaxKind::Unparsed) > 32)
        return true;
    for (NodeIndex node : tree.unparsed()) {
        const SyntaxNode &s = tree[node];
        if (s.kind != SyntaxKind::Unparsed)
            continue;
        /* (a member function's body, put off to its class's end, declares
           nothing outside it) */
        if (is_operator(tokens[s.first_token],
                        PreprocessingOpOrPunc::LeftBrace) ||
            is_operator(tokens[s.first_token], PreprocessingOpOrPunc::Colon) ||
            keyword_of(tokens[s.first_token]) == StandardKeyword::Try)
            continue;
        for (TokenIndex t = s.first_token; t < s.end_token; t++) {
            const Token &k = tokens[t];
            if (k.kind == TokenKind::Identifier && tokens.identifier(t) == name)
                return true;
            if (keyword_of(k) == StandardKeyword::Using ||
                keyword_of(k) == StandardKeyword::Namespace)
                return true;
        }
    }
    return false;
}

/*
 * [implimits]/1: "Because computers are finite, C++ implementations are
 * inevitably limited in the size of the programs they can successfully
 * process."  /2's "Nesting levels of parenthesized expressions within a
 * full-expression [256]" is a recommended minimum; the limit here is for
 * every way an expression or an initializer nests (operands of unary
 * operators and casts, the operands of ?: and of assignments, braces), so
 * that the parser's own recursion is bounded.  A tentative parse does not
 * undo having passed it: the declaration is ill-formed for it.
 */
bool Parser::nesting_within_limit(const char *what)
{
    if (nesting <= nesting_limit && !nesting_limit_exceeded)
        return true;
    if (!nesting_limit_exceeded) {
        nesting_limit_exceeded = true;
        nesting_limit_at = position;
    }
    violates(what, "implimits", position);
    return false;
}

/* (where: the parsing function that met it, which -fcxx-debug-fallbacks
   names) */
NodeIndex Parser::beyond_this_step(const char *where)
{
    if (!failure.failed)
        failure.beyond_where = where;
    failure.beyond_step = true;
    return expected("grammar of a later step", "");
}

SyntaxFacts Parser::plain_since(size_t mark)
{
    size_t count = pending.size() - mark;
    bool plain = count == 1 || count == 2;
    for (size_t i = mark; i < pending.size() && plain; i++) {
        SyntaxChild child = pending[i];
        if (child.is_token())
            plain = i != mark && tokens[TokenIndex{child.index()}].kind ==
                                     TokenKind::Identifier;
        else
            plain = tree[child.node()].facts.has(SyntaxFact::Plain);
    }
    return SyntaxFacts().with(SyntaxFact::Plain, plain);
}

NodeIndex Parser::finish_node(SyntaxKind kind, size_t mark,
                              TokenIndex first_token, SyntaxFacts facts)
{
    NodeIndex n =
        tree.make(kind, {pending.data() + mark, pending.size() - mark},
                  first_token, position, facts);
    pending.resize(mark);
    pending.append(SyntaxChild::node(n));
    return n;
}

ParserStatistics Parser::statistics()
{
    ParserStatistics s = counters;
    s.tokens = tokens.made();
    s.nodes = tree.size() - 1;
    s.lookups = names.lookups.size();
    s.unparsed = tree.count(SyntaxKind::Unparsed);
    s.erroneous = tree.count(SyntaxKind::Erroneous);
    return s;
}

Parser::TentativeParse::TentativeParse(Parser &p)
    : p(p), position(p.position), pending(p.pending.size()),
      nodes(p.tree.size()), messages(p.diagnostics.messages.size()),
      errors(p.diagnostics.error_count), lookups(p.names.lookups.size()),
      splits(p.tree.split_tokens.size()), deferrals(p.deferred.size()),
      split_active(p.split_active), split_rest(p.split_rest),
      names(p.names.journal_mark()), failure(p.failure),
      extension_diagnosed_at(p.extension_diagnosed_at)
{
    p.counters.tentative_parses++;
    p.speculation++;
    if (++p.declaration_speculations > p.speculation_limit &&
        !p.nesting_limit_exceeded) {
        /* [implimits]: every nesting check fails from here on, so the
           declaration's parse ends quickly; it is reported as this */
        p.nesting_limit_exceeded = true;
        p.nesting_limit_at = p.position;
        p.speculation_limit_exceeded = true;
    }
}

Parser::TentativeParse::~TentativeParse()
{
    p.speculation--;
    if (committed)
        return;
    p.counters.rewinds++;
    p.counters.rewound_tokens += p.position - position;
    p.position = position;
    p.pending.resize(pending);
    p.tree.truncate(nodes);
    p.diagnostics.messages.resize(messages);
    p.diagnostics.error_count = errors;
    p.names.lookups.resize(lookups);
    p.tree.split_tokens.resize(splits);
    p.deferred.resize(deferrals);
    p.split_active = split_active;
    p.split_rest = split_rest;
    p.names.rollback(names);
    p.failure = failure;
    p.extension_diagnosed_at = extension_diagnosed_at;
}

void Parser::TentativeParse::commit()
{
    committed = true;
}

namespace
{

const char *bracket_spelling(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::LeftParenthesis:
        return "(";
    case PreprocessingOpOrPunc::RightParenthesis:
        return ")";
    case PreprocessingOpOrPunc::LeftBracket:
        return "[";
    case PreprocessingOpOrPunc::RightBracket:
        return "]";
    case PreprocessingOpOrPunc::LeftBrace:
        return "{";
    default:
        return "}";
    }
}

PreprocessingOpOrPunc opening_bracket(PreprocessingOpOrPunc closing)
{
    switch (closing) {
    case PreprocessingOpOrPunc::RightParenthesis:
        return PreprocessingOpOrPunc::LeftParenthesis;
    case PreprocessingOpOrPunc::RightBracket:
        return PreprocessingOpOrPunc::LeftBracket;
    default:
        return PreprocessingOpOrPunc::LeftBrace;
    }
}

} // namespace

/* the lookahead after the bracketed group at tokens[ahead]: after the
   bracket that closes it, or the end of the translation unit */
unsigned Parser::group_end(unsigned ahead)
{
    if (closing_bracket(peek(ahead)) == PreprocessingOpOrPunc::Count)
        return ahead;
    unsigned depth = 1;
    for (TokenIndex i = position + ahead;;) {
        i = tokens.next_of(i + 1, TokenStream::brackets);
        const Token &t = tokens[i];
        const unsigned at = i.index() - position.index();
        if (t.kind == TokenKind::EndOfFile)
            return at;
        if (!is_closing_bracket(t))
            depth++;
        else if (!--depth)
            return at + 1;
    }
}

/*
 * Scaffolding: the tokens of one declaration, kept as an unparsed node
 * until its grammar is written.  Where the declaration ends is found without parsing
 * it: brackets are balanced as in [dcl.attr.grammar]'s
 *
 *     balanced-token:
 *         ( balanced-token-seq_opt )
 *         [ balanced-token-seq_opt ]
 *         { balanced-token-seq_opt }
 *         any token other than a parenthesis, a bracket, or a brace
 *
 * and outside all brackets the declaration ends with its ';', or with the
 * '}' of a body: a function-body ([dcl.fct.def.general]), a
 * namespace-body ([namespace.def]), the braces of a linkage-specification
 * ([dcl.link]) or of an export-declaration ([module.interface]).  A '{'
 * that is none of those (a class-specifier's, an enum-specifier's, a
 * braced-init-list's, a requirement-body's) is followed to the ';'.
 *
 * Which '{' is a body is a guess from the tokens before it, because the
 * grammar that decides is not written yet.  Each step replaces the guess
 * for its productions with the parse.
 */
NodeIndex Parser::unparsed_declaration()
{
    TokenIndex first = position;
    bool erroneous = false;
    /* the open brackets, innermost last, and how many of them are '{' */
    OwnedArray<TokenIndex> open;
    unsigned open_braces = 0;
    /* outside all brackets: */
    bool equal = false;            /* an '=' was seen: an initializer follows */
    bool parameters = false;       /* a ')' was seen: a function declarator */
    bool class_key = false;        /* class, struct, union or enum was seen */
    bool mem_initializers = false; /* the ':' of a ctor-initializer was seen */
    /* the open '(' follows requires; the ')' of requires ( ... ) was last */
    bool requires_group = false, requires_parameters = false;
    /* the '{' being closed is a body: the declaration ends with it */
    bool body = false;
    /* template < ... >: the '<' that are open, so that an '=' or a class-key
       of a template-parameter is not taken for the declaration's */
    unsigned angles = 0;
    bool template_head = false;
    /* namespace-body, or the braces of extern "C" and export */
    bool block_of_declarations =
        at(StandardKeyword::Namespace) ||
        (at(StandardKeyword::Inline) && at(StandardKeyword::Namespace, 1));

    for (;;) {
        const Token &t = peek();
        if (at_end()) {
            if (erroneous) {
                /* [intro.compliance]/2.2: "at least one diagnostic
                   message": the declaration has its one */
            } else if (!open.empty()) {
                const Token &opener = tokens[open.back()];
                diagnostics.issue(DiagnosticId::ParseExpectedClosing,
                                  tokens.location(position))
                    << bracket_spelling(closing_bracket(opener))
                    << bracket_spelling(
                           preprocessing_op_or_punc_primary(opener.op_or_punc))
                    << static_cast<int64_t>(tokens.position(open.back()).line);
                erroneous = true;
            } else if (position > first) {
                diagnostics.issue(DiagnosticId::ParseExpectedEndOfDeclaration,
                                  tokens.location(position - 1));
                erroneous = true;
            }
            break;
        }
        bool outside = open.empty();
        if (closing_bracket(t) != PreprocessingOpOrPunc::Count) {
            if (outside && is_operator(t, PreprocessingOpOrPunc::LeftBrace)) {
                const Token &before = tokens[position - 1];
                bool after_requires =
                    position > first &&
                    keyword_of(before) == StandardKeyword::Requires;
                bool after_group =
                    position > first &&
                    (is_operator(before,
                                 PreprocessingOpOrPunc::RightParenthesis) ||
                     is_operator(before, PreprocessingOpOrPunc::RightBrace));
                if (after_requires || requires_parameters)
                    // NOLINTNEXTLINE(bugprone-branch-clone): what { begins, in the order of the tests
                    body = false; /* requirement-body ([expr.prim.req]) */
                else if (mem_initializers)
                    /* [class.base.init]: mem-initializer-id braced-init-list,
                       or after the last mem-initializer the function-body */
                    body = after_group;
                else if (equal)
                    body = false; /* brace-or-equal-initializer */
                else if (block_of_declarations)
                    body = true;
                else if (class_key && !parameters)
                    body = false; /* class-specifier, enum-specifier */
                else
                    body = parameters; /* else: T x{...} */
            }
            if (outside) {
                /* [expr.prim.req]: requires requirement-parameter-list_opt
                   requirement-body: its ( ) is no function declarator's */
                requires_group =
                    position > first && keyword_of(tokens[position - 1]) ==
                                            StandardKeyword::Requires;
                requires_parameters = false;
            }
            if (is_operator(t, PreprocessingOpOrPunc::LeftBrace))
                open_braces++;
            open.append(position);
            consume();
            continue;
        }
        if (is_closing_bracket(t)) {
            PreprocessingOpOrPunc closing =
                preprocessing_op_or_punc_primary(t.op_or_punc);
            if (outside && enclosing_braces &&
                closing == PreprocessingOpOrPunc::RightBrace) {
                /* the '}' of the namespace-body or linkage-specification
                   the declaration is in: the declaration ended before it */
                if (position > first && !erroneous) {
                    diagnostics.issue(
                        DiagnosticId::ParseExpectedEndOfDeclaration,
                        tokens.location(position - 1));
                    erroneous = true;
                }
                break;
            }
            if (outside) {
                /* the '}' of an enclosing region is not this declaration's:
                   nothing encloses a declaration of the translation unit */
                if (!erroneous)
                    diagnostics.issue(DiagnosticId::ParseUnmatchedClosing,
                                      tokens.location(position))
                        << bracket_spelling(closing)
                        << bracket_spelling(opening_bracket(closing));
                erroneous = true;
                bool alone = position == first;
                consume();
                /* a stray bracket on its own is a declaration of its own;
                   inside a declaration, the declaration still ends at its
                   ';' */
                if (alone)
                    break;
                /* (a '}' that closes nothing is where the next declaration
                   starts, as in clang) */
                if (closing == PreprocessingOpOrPunc::RightBrace)
                    break;
                continue;
            }
            if (closing_bracket(tokens[open.back()]) != closing) {
                /* the innermost bracket is not closed here: if an outer one
                   is, the inner ones end with it; else the token is skipped */
                size_t match = open.size();
                for (size_t i = open.size(); i-- > 0;)
                    if (closing_bracket(tokens[open[i]]) == closing) {
                        match = i;
                        break;
                    }
                const Token &opener = tokens[open.back()];
                if (!erroneous)
                    diagnostics.issue(DiagnosticId::ParseExpectedClosing,
                                      tokens.location(position))
                        << bracket_spelling(closing_bracket(opener))
                        << bracket_spelling(preprocessing_op_or_punc_primary(
                               opener.op_or_punc))
                        << static_cast<int64_t>(
                               tokens.position(open.back()).line);
                erroneous = true;
                if (match == open.size()) {
                    consume();
                    continue;
                }
                /* the inner brackets left open end with the outer one */
                while (open.size() > match + 1) {
                    if (is_operator(tokens[open.back()],
                                    PreprocessingOpOrPunc::LeftBrace))
                        open_braces--;
                    open.resize(open.size() - 1);
                }
            }
            /* kept as the brackets close, not counted again: a chain of
               n brackets would cost n squared */
            if (is_operator(tokens[open.back()],
                            PreprocessingOpOrPunc::LeftBrace))
                open_braces--;
            open.resize(open.size() - 1);
            consume();
            if (!open.empty())
                continue;
            if (closing == PreprocessingOpOrPunc::RightParenthesis) {
                if (requires_group)
                    requires_parameters = true;
                else
                    parameters = true;
                /* a class-key before the parameters is the return type's; one
                   after them (a trailing-return-type's) is what a '{' is for */
                class_key = false;
                continue;
            }
            if (closing != PreprocessingOpOrPunc::RightBrace || !body)
                continue;
            /* [except.pre]: function-try-block: the handler-seq follows the
               compound-statement */
            if (at(StandardKeyword::Catch))
                continue;
            break;
        }
        if (!outside && !open_braces &&
            is_operator(t, PreprocessingOpOrPunc::Semicolon)) {
            /* a ';' inside ( ) or [ ] with no { } between: no production
               has one there, so the bracket was not closed and the
               declaration ends here */
            if (!erroneous) {
                const Token &opener = tokens[open.back()];
                diagnostics.issue(DiagnosticId::ParseExpectedClosing,
                                  tokens.location(position))
                    << bracket_spelling(closing_bracket(opener))
                    << bracket_spelling(
                           preprocessing_op_or_punc_primary(opener.op_or_punc))
                    << static_cast<int64_t>(tokens.position(open.back()).line);
            }
            erroneous = true;
            consume();
            break;
        }
        if (outside) {
            if (is_operator(t, PreprocessingOpOrPunc::Semicolon)) {
                consume();
                break;
            }
            requires_parameters = false;
            if (template_head) {
                /* template < template-parameter-list >: to its '>' */
                if (is_operator(t, PreprocessingOpOrPunc::Less))
                    angles++;
                else if (is_operator(t, PreprocessingOpOrPunc::Greater))
                    angles--;
                else if (is_operator(t,
                                     PreprocessingOpOrPunc::GreaterGreater)) {
                    if (angles >= 2)
                        angles -= 2;
                    else
                        angles = 0;
                }
                consume();
                if (!angles)
                    template_head = false;
                continue;
            }
            if (at(StandardKeyword::Template) &&
                at(PreprocessingOpOrPunc::Less, 1)) {
                template_head = true;
                angles = 0;
                consume();
                continue;
            }
            if (is_operator(t, PreprocessingOpOrPunc::Equal)) {
                /* operator= is a name, not an initializer */
                if (!(position > first && keyword_of(tokens[position - 1]) ==
                                              StandardKeyword::Operator))
                    equal = true;
            } else if (is_operator(t, PreprocessingOpOrPunc::Colon)) {
                if (parameters && !equal)
                    mem_initializers = true;
            } else if (t.kind == TokenKind::Keyword) {
                if (keyword_of(t) == StandardKeyword::Class ||
                    keyword_of(t) == StandardKeyword::Struct ||
                    keyword_of(t) == StandardKeyword::Union ||
                    keyword_of(t) == StandardKeyword::Enum)
                    class_key = true;
                else if (keyword_of(t) == StandardKeyword::Namespace && !equal)
                    /* [namespace.def]: inline_opt namespace ... {, also
                       after export ([module.interface]) or attributes;
                       namespace X = Y; is an alias and has no body */
                    block_of_declarations = true;
            } else if ((t.kind == TokenKind::Literal &&
                        t.literal == LiteralKind::StringLiteral &&
                        position == first + 1 &&
                        keyword_of(tokens[first]) == StandardKeyword::Extern &&
                        at(PreprocessingOpOrPunc::LeftBrace, 1)) ||
                       /* [module.interface]: export { declaration-seq_opt } */
                       (position == first && at(StandardKeyword::Export) &&
                        at(PreprocessingOpOrPunc::LeftBrace, 1))) {
                /* [dcl.link]: extern string-literal { declaration-seq_opt } */
                block_of_declarations = true;
            }
        }
        consume();
    }
    /* the declaration is not read, so a member template it declares is not
       known: any name in it may be one
       (declared_names::declared_as_member_template) */
    for (TokenIndex i = first; i < position; i++)
        if (tokens[i].kind == TokenKind::Identifier)
            names.assume_member_template(tokens.identifier(i));
    SyntaxKind kind = SyntaxKind::Unparsed;
    if (erroneous)
        kind = SyntaxKind::Erroneous;
    NodeIndex n = tree.make(kind, {}, first, position);
    add(n);
    return n;
}

/*
 * Scaffolding: the tokens of a part of the grammar that is not written yet
 * (an expression, an initializer-clause, an array bound), up to one of the
 * stops outside all brackets.  A closing bracket outside all brackets ends
 * it too: it is the enclosing production's.
 */
NodeIndex Parser::unparsed_until(const PreprocessingOpOrPunc *stops,
                                 size_t stop_count)
{
    TokenIndex first = position;
    unsigned depth = 0;
    /* [temp.names]/3: a '<' after a name lookup finds a template opens a
       template-argument-list, whose ',' is no stop: the bracket depth at
       each open one, innermost last */
    OwnedArray<unsigned> angles;
    while (!at_end()) {
        const Token &t = peek();
        if (!depth && angles.empty()) {
            bool stop = is_closing_bracket(t);
            for (size_t i = 0; i < stop_count && !stop; i++)
                stop = is_operator(t, stops[i]);
            if (stop)
                break;
        }
        if (is_operator(t, PreprocessingOpOrPunc::Less) && position > first &&
            tokens[position - 1].kind == TokenKind::Identifier &&
            (is_template_kind(
                 names.lookup_unqualified(tokens.identifier(position - 1))) ||
             names.declared_as_member_template(
                 tokens.identifier(position - 1))))
            angles.append(depth);
        else if (!angles.empty() && angles.back() == depth &&
                 is_operator(t, PreprocessingOpOrPunc::Greater))
            angles.resize(angles.size() - 1);
        else if (!angles.empty() && angles.back() == depth &&
                 is_operator(t, PreprocessingOpOrPunc::GreaterGreater)) {
            angles.resize(angles.size() - 1);
            if (!angles.empty() && angles.back() == depth)
                angles.resize(angles.size() - 1);
        } else if (closing_bracket(t) != PreprocessingOpOrPunc::Count)
            depth++;
        else if (is_closing_bracket(t)) {
            if (!depth)
                break;
            depth--;
            while (!angles.empty() && angles.back() > depth)
                angles.resize(angles.size() - 1);
        }
        consume();
    }
    if (position == first)
        return 0;
    NodeIndex n = tree.make(SyntaxKind::Unparsed, {}, first, position);
    add(n);
    return n;
}

/* ( ... ), [ ... ] or { ... } at the current token, kept as its tokens */
NodeIndex Parser::unparsed_group()
{
    TokenIndex first = position;
    OwnedArray<PreprocessingOpOrPunc> closers;
    do {
        const Token &t = peek();
        PreprocessingOpOrPunc closing = closing_bracket(t);
        if (closing != PreprocessingOpOrPunc::Count)
            closers.append(closing);
        else if (is_closing_bracket(t)) {
            if (preprocessing_op_or_punc_primary(t.op_or_punc) !=
                closers.back()) {
                position = first;
                return expected(bracket_spelling(closers.back()),
                                "lex.operators");
            }
            closers.resize(closers.size() - 1);
        }
        consume();
    } while (!closers.empty() && !at_end());
    if (!closers.empty())
        return expected(bracket_spelling(closers.back()), "lex.operators");
    NodeIndex n = tree.make(SyntaxKind::Unparsed, {}, first, position);
    add(n);
    return n;
}

} // namespace cplusplus

} // extern "C++"
