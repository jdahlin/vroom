/* cxx-token-test: pp::cxx_token_next's tokens of a source in memory */
#include <stdio.h>
#include <string.h>

#include "frontend/pp/cxx.h"

int main()
{
    static const char source[] =
        "#define CMP(a, b) a<=>b\n"
        "CMP(x, y) x.*p a->*b a<=>b a<= >b . * v<::n> v<:::n>\n"
        "\"a\"s 'c'_x \"%\"PRIu L\"w\"_w\n";
    /* a token a word: its spelling, then what kind does not say */
    static const char expected[] =
        "x <=>(1) y x .*(2) p a ->*(3) b a <=>(1) b a <= > b . * v < :: n > "
        "v <: :: n > \"a\"s[1] 'c'_x[2] \"%\" PRIu L\"w\"_w[2] ";
    pp::Opts o = {};
    o.main = "cxx-token-test.cpp";
    o.main_src = source;
    o.main_len = sizeof source - 1;
    o.predef = "";
    o.cxx = 20;
    pp::Context *p = pp::pp_open(&o);
    if (!p)
        return 2;
    char out[1024];
    size_t n = 0;
    for (;;) {
        pp::CxxToken t;
        pp::cxx_token_next(p, &t);
        if (t.token.kind == lex::LexTokenEof)
            break;
        n += static_cast<size_t>(snprintf(out + n, sizeof out - n, "%.*s",
                                          static_cast<int>(t.token.len),
                                          t.token.s));
        if (t.punct != pp::CxxPunct::None)
            n += static_cast<size_t>(snprintf(out + n, sizeof out - n, "(%d)",
                                              static_cast<int>(t.punct)));
        if (t.suffix_length)
            n += static_cast<size_t>(
                snprintf(out + n, sizeof out - n, "[%u]", t.suffix_length));
        n += static_cast<size_t>(snprintf(out + n, sizeof out - n, " "));
    }
    pp::pp_close(p);
    if (strcmp(out, expected)) {
        fprintf(stderr, "got:      %s\nexpected: %s\n", out, expected);
        return 1;
    }
    return 0;
}
