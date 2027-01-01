/*
 * dump.h: the C++ front end's developer outputs, which the driver writes
 * for `vcc -x c++ -fsyntax-only -fcxx-dump=WHAT[,WHAT...] FILE`
 * (driver/compile.cpp).  src/scripts/cxx-lex.py, cxx-pp.py, and cxx-parse.py
 * compare them with what clang says about the same file.
 *
 * Each output belongs to the phase that makes it: the translation unit is
 * taken only as far as the deepest output asked for, so that the
 * diagnostics are that phase's (a lexing dump does not report a parse
 * error).  The outputs go to stdout in the order of the table below,
 * diagnostics to stderr.
 */
#ifndef VCC_CPLUSPLUS_DUMP_H
#define VCC_CPLUSPLUS_DUMP_H

namespace cplusplus
{

/* X(identifier, name, phase, what it writes) */
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): an X-macro list, for an enum and its table
#define CPLUSPLUS_DUMPS(X)                                                     \
    X(Selftest, "selftest", None,                                              \
      "the tables no rule uses yet, and the claims' encoding (no input "       \
      "read)")                                                                 \
    X(Preprocessed, "preprocessed", Preprocessing,                             \
      "phase 4's tokens, a line where a line started (clang "                  \
      "-E -P without its spacing)")                                            \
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
      "per child node its productions do not allow (syntax-views.h): "         \
      "parent kind, child kind, FILE:LINE:COL")                                \
    X(ParserStats, "parser-stats", Parsing,                                    \
      "tokens, nodes, tentative parses, lookups, unparsed nodes")              \
    X(DeclarationClaims, "declaration-claims", Analysis,                       \
      "per declared name: the type analysis gave it")                          \
    X(LookupClaims, "lookup-claims", Analysis,                                 \
      "per name lookup resolved: the declaration it found")                    \
    X(LayoutClaims, "layout-claims", Analysis,                                 \
      "per complete class: its size, data size and alignment, and the "        \
      "offset of each base and non-static data member")

enum class DumpPhase { None, Preprocessing, Parsing, Analysis };

enum class DumpOutput : uint32_t {
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): a row of CPLUSPLUS_DUMPS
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
    bool has(DumpOutput d) const
    {
        return outputs & (1u << static_cast<uint32_t>(d));
    }
    /* the deepest phase an output asked for needs */
    DumpPhase phase() const;
};

/* -fcxx-dump=LIST: adds the outputs to r; false at an unknown name (bad:
   the rest from it) */
bool dump_request_parse(std::string_view list, DumpRequest &r,
                        std::string_view &bad);
/* -fcxx-dump=help: the table */
void dump_help(common::Buffer *out);

/* selftest: true when every check holds; a line per failure on out */
bool dump_selftest(common::Buffer *out);
bool dump_parsing_selftest(common::Buffer *out);

/* preprocessed: the C preprocessor's tokens, read to the end of the file */
void dump_preprocessed(TokenStream &tokens, common::Buffer *out);

/* parser-tokens: the token stream, before any parse */
void dump_parser_tokens(const DumpRequest &r, SourceFiles &files,
                        TokenStream &tokens, DiagnosticConsumer &diagnostics,
                        common::Buffer *out);

/* syntax, expression-claims, declarator-claims, declarations,
   parser-stats */
void dump_parsing(const DumpRequest &r, const SyntaxTree &tree,
                  TokenStream &tokens, Parser &p, common::Buffer *out);

/* a token as clang -cc1 -dump-raw-tokens / -dump-tokens prints it */
void dump_token(common::Buffer *out, const char *name, const char *spelling,
                size_t n, SourcePosition p, Optional<const SourceFiles &> files,
                const PreprocessingToken &pp, bool raw,
                CheckedSpan<const unsigned char> physical);

} // namespace cplusplus

#endif
