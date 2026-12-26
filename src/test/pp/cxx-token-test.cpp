/* cxx-token-test: pp::cxx_token_next's tokens of a source in memory */
#include <array>
#include <stdio.h>
#include <string.h>

#include "frontend/cplusplus/cplusplus.h"
#include "frontend/pp/cxx.h"

namespace pp
{

/* each token as used (line:column) and as written */
static int locations(pp::Opts o)
{
    static constexpr const char *source = "#define M(a) a+__LINE__\n"
                                 "  M(x) y\n";
    static constexpr const char *expected =
        "x 2:5 2:5 + 2:6 1:15 2 2:6 - y 2:8 2:8 ";
    o.main_src = source;
    o.main_len = strlen(source);
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    std::array<char, 1024> out{};
    size_t n = 0;
    for (;;) {
        pp::CxxToken t{};
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        const char *name = nullptr;
        uint32_t length = 0, line = 0, column = 0;
        uint32_t written = pp::cxx_spelling_location(p, &t);
        pp::location_describe(p, t.token.loc, &name, &length, &line, &column);
        n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n,
                                          "%.*s %u:%u ",
                                          static_cast<int>(t.token.len),
                                          t.token.s, line, column));
        if (written) {
            pp::location_describe(p, written, &name, &length, &line, &column);
            n += static_cast<size_t>(
                snprintf(out.data() + n, out.size() - n, "%u:%u ", line, column));
        } else {
            n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n, "- "));
        }
    }
    pp::pp_close(p);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    return 0;
}

/* a header without a guard included twice: a macro's token of the second
   inclusion is spelled in that inclusion's entry (where it was included
   from), also when macros of another file were expanded in between */
static int included_twice(pp::Opts o)
{
    static constexpr const char *path = "cxx-token-test-twice.h";
    static constexpr const char *text = "#define TWICE(a) a(\n"
                                        "TWICE(x)\n"
                                        "#undef TWICE\n";
    static constexpr const char *source =
        "#include \"cxx-token-test-twice.h\"\n"
        "#define MAIN(a) a(\n"
        "MAIN(y)\n"
        "#include \"cxx-token-test-twice.h\"\n";
    /* per left parenthesis: the line its file was included at (0: none) */
    static constexpr const char *expected = "1 0 4 ";
    FILE *w = fopen(path, "w");

    if (!w || fputs(text, w) < 0 || fclose(w))
        return 2;
    o.main_src = source;
    o.main_len = strlen(source);
    /* (a replay of the header cache has no entry of its own to find) */
    o.no_header_cache = 1;
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    std::array<char, 256> out{};
    size_t n = 0;
    for (;;) {
        pp::CxxToken t{};
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        if (t.token.kind != lex::LexTokenLeftParen)
            continue;
        const char *name = nullptr;
        uint32_t length = 0, line = 0, column = 0;
        uint32_t written = pp::cxx_spelling_location(p, &t);
        uint32_t from = pp::location_included_from(p, written);
        if (from)
            pp::location_describe(p, from, &name, &length, &line, &column);
        n += static_cast<size_t>(
            snprintf(out.data() + n, out.size() - n, "%u ", line));
    }
    pp::pp_close(p);
    remove(path);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    return 0;
}

/* spellings without splices, but for those a raw string holds */
static int spellings(pp::Opts o)
{
    static constexpr const char *source = "a\\\nb \"c\\\nd\"_x "
                                          "u8\\\nR\"(e\\\nf)\"\n";
    static constexpr const char *expected =
        "ab|\"cd\"_x|u8R\"(e\\\nf)\"|";
    o.main_src = source;
    o.main_len = strlen(source);
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    std::array<char, 256> out{};
    size_t n = 0;
    for (;;) {
        pp::CxxToken t{};
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        std::array<char, 64> buf{};
        size_t length = 0;
        const char *s = pp::cxx_token_spell(&t, buf.data(), &length);
        n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n,
                                          "%.*s|", static_cast<int>(length),
                                          s));
    }
    pp::pp_close(p);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    return 0;
}

/* pragmas where they stand, with their lines */
static int pragmas(pp::Opts o)
{
    static constexpr const char *source =
        "#pragma pack(push, 1)\n"
        "#pragma GCC target(\"avx2\")\n"
        "#define P(x) _Pragma(#x)\n"
        "a P(pack(pop)) b\n"
        "#pragma STDC FENV_ROUND FE_UPWARD\n"
        "#pragma clang fp contract(off)\n";
    static constexpr const char *expected =
        "1[pack(push, 1)] 2[GCC target(\"avx2\")] a 4[pack(pop)] b "
        "5[STDC FENV_ROUND FE_UPWARD] 6[clang fp contract(off)] ";
    o.main_src = source;
    o.main_len = strlen(source);
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    std::array<char, 512> out{};
    size_t n = 0;
    for (;;) {
        pp::CxxToken t{};
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        size_t length = 0;
        const char *text = pp::cxx_pragma_text(&t, &length);
        if (!text) {
            n += static_cast<size_t>(
                snprintf(out.data() + n, out.size() - n, "%.*s ",
                         static_cast<int>(t.token.len), t.token.s));
            continue;
        }
        const char *name = nullptr;
        uint32_t name_length = 0, line = 0, column = 0;
        pp::location_describe(p, t.token.loc, &name, &name_length, &line,
                              &column);
        n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n,
                                          "%u[%.*s] ", line,
                                          static_cast<int>(length), text));
    }
    pp::pp_close(p);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    return 0;
}

/* the front end's position queries, answered by this preprocessor */
static int positions(pp::Opts o)
{
    static constexpr const char *source = "a\n"
                                          "#line 40 \"other.h\"\n"
                                          "  b\n"
                                          "# 7 \"sys.h\" 3\n"
                                          "c\n"
                                          "#line 30\n"
                                          "d\n"
                                          "# 9 \"u.c\" 2\n"
                                          "e\n";
    static constexpr const char *expected =
        "a cxx-token-test.cpp:1:1 0 b other.h:40:3 0 c sys.h:7:1 1 d sys.h:30:1 1 e u.c:9:1 0 ";
    o.main_src = source;
    o.main_len = strlen(source);
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    cplusplus::ImplementationDefinedBehavior behavior;
    cplusplus::DiagnosticOptions options;
    cplusplus::OwnedObject<cplusplus::DiagnosticConsumer> diagnostics(options);
    cplusplus::OwnedObject<cplusplus::SourceFiles> files(behavior,
                                                         *diagnostics);
    cplusplus::SourceFiles &sources = *files;
    sources.c_preprocessor = *p;
    std::array<char, 512> out{};
    size_t n = 0;
    for (;;) {
        pp::CxxToken t{};
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        cplusplus::SourcePosition at = sources.position(t.token.loc);
        n += static_cast<size_t>(snprintf(
            out.data() + n, out.size() - n, "%.*s %s:%u:%u %d ",
            static_cast<int>(t.token.len), t.token.s, at.file_name, at.line,
            at.column,
            static_cast<int>(sources.in_system_header(t.token.loc))));
    }
    pp::pp_close(p);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    return 0;
}

/* phase 7 of this preprocessor's tokens, by the front end */
/* main_enter: the prefix read first, then definitions and the main file */
static int entered_later(pp::Opts o)
{
    static constexpr const char *path = "cxx-token-test-main.cpp";
    static constexpr const char *text = "int FROM_PREFIX later __INCLUDE_LEVEL__\n";
    static constexpr const char *define = "#define later LATER\n";
    static constexpr const char *expected = "int a ; int b LATER 0 ";
    std::array<char, 256> out{};
    size_t n = 0;
    FILE *w = fopen(path, "w");

    if (!w || fputs(text, w) < 0 || fclose(w))
        return 2;
    o.main_src = "";
    o.main_len = 0;
    o.predef = "#define FROM_PREFIX b\nint a;\n";
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    for (int part = 0; part < 2; part++) {
        for (;;) {
            pp::CxxToken t{};

            pp::cxx_token_next(p, &t);
            if (t.token.kind == lex::LexTokenEof)
                break;
            n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n,
                                              "%.*s ",
                                              static_cast<int>(t.token.len),
                                              t.token.s));
        }
        if (!part && !pp::main_enter(p, {.path = path,
                                        .text = nullptr,
                                        .text_length = 0,
                                        .definitions = define,
                                        .definitions_length = strlen(define),
                                        .search = nullptr}))
            return 2;
    }
    pp::pp_close(p);
    remove(path);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    return 0;
}

static int converted(pp::Opts o)
{
    static constexpr const char *source =
        "int x\\u00e9 <=> and <: 42 'a' \"b\" L\"c\" \"d\"_w true\n";
    static constexpr const char *expected =
        "keyword identifier:x\xc3\xa9 <=> && [ 42 97 s2 "
        "ud 1 ";
    o.main_src = source;
    o.main_len = strlen(source);
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    cplusplus::ImplementationDefinedBehavior behavior;
    cplusplus::DiagnosticOptions options;
    cplusplus::OwnedObject<cplusplus::DiagnosticConsumer> diagnostics(options);
    cplusplus::OwnedObject<cplusplus::SourceFiles> files(behavior,
                                                         *diagnostics);
    cplusplus::SourceFiles &sources = *files;
    cplusplus::OwnedArray<pp::CxxToken> tokens;
    pp::temporary_hold(p, 1);
    for (;;) {
        pp::CxxToken t{};
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        tokens.append(t);
    }
    std::array<char, 512> out{};
    size_t n = 0;
    for (size_t i = 0; i < tokens.size();) {
        size_t count = 1;
        /* "b" L"c": [lex.phases]/1.6 */
        if (tokens[i].token.kind == lex::LexTokenString && i == 7)
            count = 2;
        cplusplus::Token t = sources.convert(&tokens[i], count);
        i += count;
        const char *s = "?";
        size_t length = 1;
        unsigned value = 0;
        if (t.kind == cplusplus::TokenKind::Keyword) {
            if (t.literal == cplusplus::LiteralKind::BooleanLiteral)
                value = 1;
            s = "keyword";
            if (value)
                s = "1";
            length = strlen(s);
        } else if (t.kind == cplusplus::TokenKind::Identifier) {
            s = sources.identifiers.spelling(t.identifier - 1, &length);
            n += static_cast<size_t>(
                snprintf(out.data() + n, out.size() - n, "identifier:"));
        } else if (t.kind == cplusplus::TokenKind::OperatorOrPunctuator) {
            s = cplusplus::preprocessing_op_or_punc_spelling(t.op_or_punc);
            length = strlen(s);
        } else if (t.literal == cplusplus::LiteralKind::StringLiteral) {
            n += static_cast<size_t>(snprintf(
                out.data() + n, out.size() - n, "s%u ",
                static_cast<unsigned>(sources.value_of(t).string_length)));
            continue;
        } else if (t.literal == cplusplus::LiteralKind::UserDefinedLiteral) {
            s = "ud";
            length = 2;
        } else {
            n += static_cast<size_t>(snprintf(
                out.data() + n, out.size() - n, "%u ",
                static_cast<unsigned>(sources.value_of(t).value)));
            continue;
        }
        n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n,
                                          "%.*s ", static_cast<int>(length),
                                          s));
    }
    pp::temporary_hold(p, 0);
    pp::pp_close(p);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    return 0;
}

} // namespace pp

int main()
{
    static constexpr const char *source =
        "#define CMP(a, b) a<=>b\n"
        "CMP(x, y) x.*p a->*b a<=>b a<= >b . * v<::n> v<:::n>\n"
        "\"a\"s 'c'_x \"%\"PRIu L\"w\"_w\n";
    /* a token a word: its spelling, then what kind does not say */
    static constexpr const char *expected =
        "x <=>(1) y x .*(2) p a ->*(3) b a <=>(1) b a <= > b . * v < :: n > "
        "v <: :: n > \"a\"s[1] 'c'_x[2] \"%\" PRIu L\"w\"_w[2] ";
    pp::Opts o = {};
    o.main = "cxx-token-test.cpp";
    o.main_src = source;
    o.main_len = strlen(source);
    o.predef = "";
    o.cxx = 20;
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    std::array<char, 1024> out{};
    size_t n = 0;
    for (;;) {
        pp::CxxToken t{};
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n, "%.*s",
                                          static_cast<int>(t.token.len),
                                          t.token.s));
        if (t.punct != pp::CxxPunct::None)
            n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n, "(%d)",
                                              static_cast<int>(t.punct)));
        if (t.suffix_length)
            n += static_cast<size_t>(
                snprintf(out.data() + n, out.size() - n, "[%u]", t.suffix_length));
        n += static_cast<size_t>(snprintf(out.data() + n, out.size() - n, " "));
    }
    pp::pp_close(p);
    if (strcmp(out.data(), expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out.data(), expected);
        return 1;
    }
    int failed = pp::locations(o);
    if (failed)
        return failed;
    failed = pp::included_twice(o);
    if (failed)
        return failed;
    failed = pp::spellings(o);
    if (failed)
        return failed;
    failed = pp::pragmas(o);
    if (failed)
        return failed;
    failed = pp::positions(o);
    if (failed)
        return failed;
    failed = pp::entered_later(o);
    if (failed)
        return failed;
    return pp::converted(o);
}
