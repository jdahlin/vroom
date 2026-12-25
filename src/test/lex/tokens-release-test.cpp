/* tokens-release-test: lex::thread_tokens_release gives a cached file's
   tokens back and lex::file_tokens_restore lexes them again, the same; a
   file lexed after the release is not touched.  The files to read are the
   arguments: two, the first with pages of tokens. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/intern.h"
#include "frontend/lex/lex.h"

static int fail(const char *what)
{
    fprintf(stderr, "tokens-release-test: %s\n", what);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return fail("usage: tokens-release-test FILE OTHER");
    common::intern_init();
    const lex::File *first = lex::file_get(argv[1], strlen(argv[1]));
    if (!first || first->ntok < 16)
        return fail("the first file is not read");
    size_t bytes = (first->ntok + 1) * sizeof(lex::Token);
    auto *before = static_cast<lex::Token *>(malloc(bytes));
    if (!before)
        return fail("out of memory");
    memcpy(before, first->tok, bytes);
    /* not given back: restoring changes nothing */
    const lex::Token *at = first->tok;
    lex::file_tokens_restore(first);
    if (first->tok != at)
        return fail("tokens that were not given back were lexed again");

    lex::thread_tokens_release();
    const lex::File *second = lex::file_get(argv[2], strlen(argv[2]));
    if (!second || second->ntok < 16)
        return fail("the second file is not read");
    at = second->tok;
    lex::file_tokens_restore(second);
    if (second->tok != at)
        return fail("a file lexed after the release was lexed again");

    at = first->tok;
    lex::file_tokens_restore(first);
    if (first->tok == at)
        return fail("the first file's tokens were not given back");
    if (first->ntok + 1 != bytes / sizeof(lex::Token) ||
        memcmp(before, first->tok, bytes) != 0)
        return fail("the restored tokens differ");
    /* once: they are there now */
    at = first->tok;
    lex::file_tokens_restore(first);
    if (first->tok != at)
        return fail("restored tokens were lexed a second time");
    /* a second release takes the second file's and the restored ones */
    lex::thread_tokens_release();
    lex::file_tokens_restore(first);
    lex::file_tokens_restore(second);
    if (memcmp(before, first->tok, bytes) != 0 || second->tok == at)
        return fail("the tokens restored after a second release differ");
    free(before);
    puts("tokens-release-test: ok");
    return 0;
}
