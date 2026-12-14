/*
 * dump.h: the C++ front end's developer outputs, which the driver writes
 * for `vcc -x c++ -fsyntax-only -fcxx-dump=WHAT[,WHAT...] FILE`
 * (driver/compile.cpp).  bench/cxx-lex.py, cxx-pp.py, cxx-parse.py and
 * vtest suite cxx-sema compare them with what clang says about the same file.
 *
 * Each output belongs to the phase that makes it: the translation unit is
 * taken only as far as the deepest output asked for, so that the
 * diagnostics are that phase's (a lexing dump does not report a parse
 * error).  The outputs go to stdout in the order of the table below,
 * diagnostics to stderr.
 */
#ifndef VCC_CPLUSPLUS_DUMP_H
#define VCC_CPLUSPLUS_DUMP_H

#include <stdint.h>

#include "frontend/cplusplus/parse.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* X(identifier, name, phase, what it writes) */
#define CPLUSPLUS_DUMPS(X)                                                     \
    X(Selftest, "selftest", None,                                              \
      "the tables no rule uses yet, and the claims' encoding (no input "       \
      "read)")                                                                 \
    X(RawTokens, "raw-tokens", Lexing,                                         \
      "phase 3: preprocessing tokens, white space and comments, as clang "     \
      "-cc1 -dump-raw-tokens")                                                 \
    X(Definitions, "definitions", Preprocessing,                               \
      "the macros defined at the end, as clang -E -dM")                        \
    X(Preprocessed, "preprocessed", Preprocessing,                             \
      "phase 4's tokens, a line where a line started (clang "                  \
      "-E -P without its spacing)")                                            \
    X(Tokens, "tokens", Preprocessing,                                         \
      "phase 7's tokens, as clang -cc1 -dump-tokens")                          \
    X(LiteralClaims, "literal-claims", Preprocessing,                          \
      "each literal's type and value as static_asserts for clang")             \
    X(ParserTokens, "parser-tokens", Parsing,                                  \
      "phase 7's tokens through the parser's token stream, as tokens")         \
    X(Syntax, "syntax", Parsing,                                               \
      "the syntax tree, a nonterminal or token per line")                      \
    X(ExpressionClaims, "expression-claims", Parsing,                          \
      "per expression: its tokens, and the same with every operator's "        \
      "operands parenthesized as the tree has them")                           \
    X(DeclaratorClaims, "declarator-claims", Parsing,                          \
      "per declared name: the type its declarator gives it")                   \
    X(Declarations, "declarations", Parsing,                                   \
      "per declaration: its kind, first and last token, erroneous and "        \
      "unparsed parts")                                                        \
    X(SyntaxConformance, "syntax-conformance", Parsing,                        \
      "per child node its productions do not allow (syntax-views.inc): "       \
      "parent kind, child kind, FILE:LINE:COL")                                \
    X(ParserStats, "parser-stats", Parsing,                                    \
      "tokens, nodes, tentative parses, lookups, unparsed nodes")              \
    X(Analysis, "analysis", Analysis,                                          \
      "per declaration: its kind, first and last token, and well-formed, "     \
      "ill-formed, not-parsed or unsupported=[SUBCLAUSE]")                     \
    X(Unsupported, "unsupported", Analysis,                                    \
      "per construct without rules: [SUBCLAUSE] nonterminal FILE:LINE:COL, a " \
      "tab and its detail, a tab and vcc's check; for a name held by a "       \
      "declaration not analysed, a tab and held=FILE:LINE:COL of it")          \
    X(DeclarationClaims, "declaration-claims", Analysis,                       \
      "per declared name: the type analysis gave it")                          \
    X(TypeClaims, "type-claims", Analysis,                                     \
      "per typed expression: its type, value category and constant value")     \
    X(LookupClaims, "lookup-claims", Analysis,                                 \
      "per name lookup resolved: the declaration it found")                    \
    X(Bindings, "bindings", Analysis,                                          \
      "per identifier token: FILE, OFFSET, spelling, role and its entity's "   \
      "KIND and FILE:OFFSET key (vref)")                                       \
    X(CheckTree, "check-tree", Analysis,                                       \
      "the semantic tree of each well-formed definition is complete: a "       \
      "line per problem")                                                      \
    X(Tree, "tree", Analysis,                                                  \
      "the semantic tree of each definition, a node per line")                 \
    X(Symbols, "symbols", Analysis,                                            \
      "per function and variable of a well-formed declaration: its symbol")    \
    X(MicrosoftSymbols, "microsoft-symbols", Analysis,                         \
      "per declaration: its Microsoft x64 symbol, or unsupported")             \
    X(MicrosoftLayoutClaims, "microsoft-layout-claims", Analysis,              \
      "per complete class: Microsoft x64 size, alignment and member offsets")  \
    X(LayoutClaims, "layout-claims", Analysis,                                 \
      "per complete class: its size, data size and alignment, and the "        \
      "offset of each base and non-static data member")                        \
    X(Stats, "stats", Analysis, "declarations by result, types, entities")

enum class DumpPhase { None, Lexing, Preprocessing, Parsing, Analysis };

enum class DumpOutput : uint32_t {
#define X(identifier, name, phase, what) identifier,
    CPLUSPLUS_DUMPS(X)
#undef X
        Count
};

/* the outputs asked for, and the options that change them */
struct DumpRequest {
    uint32_t outputs = 0;
    /* -fcxx-phase4-diagnostics-only: phase 7's diagnostics are not issued
       (clang -cc1 -dump-tokens does not convert literals) */
    bool phase4_diagnostics_only = false;
    /* -fcxx-debug-fallbacks: the parser reports each declaration it keeps
       as tokens */
    bool debug_fallbacks = false;
    /* -fcxx-speculation-limit=N: the parser's tentative parses per
       declaration (0: its default), to test the limit */
    uint32_t speculation_limit = 0;
    /* -fcxx-dump-sections: a line `#cxx-dump NAME` before each analysis
       output, so that one run's outputs can be told apart
       (vtest suite cxx-sema asks for all of its outputs in one run) */
    bool sections = false;
    /* -fcxx-dump-names=NAME[,NAME...]: bindings writes only the tokens
       spelled as one of them (vpp --rename-symbol asks for two); "":
       every token */
    const char *names = "";

    bool has(DumpOutput d) const
    {
        return outputs & (1u << static_cast<uint32_t>(d));
    }
    /* the deepest phase an output asked for needs */
    DumpPhase phase() const;
};

/* -fcxx-dump=LIST: adds the outputs to r; false at an unknown name (*bad
   the name) */
bool dump_request_parse(const char *list, DumpRequest &r, const char **bad);
/* -fcxx-dump=help: the table */
void dump_help(common::Buffer *out);

/* selftest: true when every check holds; a line per failure on out
   (dump_selftest runs both) */
bool dump_selftest(common::Buffer *out);
bool dump_parsing_selftest(common::Buffer *out);
bool dump_analysis_selftest(common::Buffer *out);

/* raw-tokens: phase 3 alone, on the file as it is, its diagnostics
   rendered on messages; false if it cannot be read */
bool dump_raw_tokens(const char *path,
                     const ImplementationDefinedBehavior &behavior,
                     DiagnosticConsumer &diagnostics, common::Buffer *out,
                     common::Buffer *messages);

/* definitions, preprocessed, tokens, literal-claims: through phase 7,
   tokens taken from pp */
void dump_preprocessing(const DumpRequest &r, SourceFiles &files,
                        Preprocessor &pp, DiagnosticConsumer &diagnostics,
                        common::Buffer *out);

/* parser-tokens: the token stream, before any parse */
void dump_parser_tokens(const DumpRequest &r, SourceFiles &files,
                        TokenStream &tokens, DiagnosticConsumer &diagnostics,
                        common::Buffer *out);

/* syntax, expression-claims, declarator-claims, declarations,
   parser-stats */
void dump_parsing(const DumpRequest &r, const SyntaxTree &tree,
                  TokenStream &tokens, Parser &p, common::Buffer *out);

/* analysis, unsupported, declaration-claims, type-claims, lookup-claims,
   check-tree, tree, symbols, layout-claims, stats */
void dump_analysis(const DumpRequest &r, const SemanticAnalysis &analysis,
                   const SyntaxTree &tree, TokenStream &tokens,
                   common::Buffer *out);

/* a token as clang -cc1 -dump-raw-tokens / -dump-tokens prints it */
void dump_token(common::Buffer *out, const char *name, const char *spelling,
                size_t n, SourcePosition p, Optional<const SourceFiles &> files,
                const PreprocessingToken &pp, bool raw,
                CheckedSpan<const unsigned char> physical);

} // namespace cplusplus

#endif
