/* tokens-release-test: lex::cache_contents_release gives a cached file's
   bytes and tokens back, lex::file_bytes_need reads the bytes again and
   lex::file_tokens_restore lexes the tokens again, the same; a file lexed
   after the release is not touched.  The files to read are the
   arguments: two, the first with pages of tokens. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/intern.h"
#include "frontend/lex/lex.h"
#include "port/thread.h"

static int fail(const char *what)
{
    fprintf(stderr, "tokens-release-test: %s\n", what);
    return 1;
}

/* another thread, which lexed nothing, asks for the tokens */
static void restore_elsewhere(const lex::File *file)
{
    lex::file_tokens_restore(file);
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
    auto *text = static_cast<char *>(malloc(first->size));
    if (!text)
        return fail("out of memory");
    memcpy(text, first->src, first->size);
    /* not given back: restoring changes nothing */
    const lex::Token *at = first->tok;
    lex::file_tokens_restore(first);
    if (first->tok != at)
        return fail("tokens that were not given back were lexed again");

    lex::cache_contents_release();
    /* its bytes went too, and are read again from the file */
    const char *text_at = first->src;
    lex::file_bytes_need(first);
    if (first->src == text_at)
        return fail("the first file's bytes were not given back");
    if (memcmp(text, first->src, first->size) != 0)
        return fail("the bytes read again differ");
    text_at = first->src;
    lex::file_bytes_need(first);
    if (first->src != text_at)
        return fail("bytes that are there were read a second time");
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
    /* a second release takes the second file's and the restored ones; a
       code generation worker prints a diagnostic on its own thread */
    lex::cache_contents_release();
    const lex::Token *second_at = second->tok;
    at = first->tok;
    port::OwnedThread worker(restore_elsewhere, first);
    worker.join();
    if (first->tok == at)
        return fail("another thread did not see the tokens as given back");
    lex::file_tokens_restore(second);
    if (memcmp(before, first->tok, bytes) != 0 || second->tok == second_at)
        return fail("the tokens restored after a second release differ");
    if (memcmp(text, first->src, first->size) != 0)
        return fail("the bytes after a second release differ");
    free(text);
    free(before);
    puts("tokens-release-test: ok");
    return 0;
}
