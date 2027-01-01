/* tokens-release-test: lex::cache_contents_release gives a cached file's
   bytes and tokens back, lex::file_bytes_need reads the bytes again and
   lex::file_tokens_restore lexes the tokens again, the same; a file lexed
   after the release is not touched; a file changed or removed since it was
   read comes back as blank lines, never as other text.  The arguments: two
   files to read, the first with pages of tokens, and a path prefix for
   files written here. */
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/intern.h"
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

/* a file of a few pages at `path`, read into the cache */
static const lex::File *scratch_file(const char *path)
{
    FILE *out = fopen(path, "wb");
    if (!out)
        return nullptr;
    for (int i = 0; i < 600; i++)
        fprintf(out, "extern int scratch_line_%d;\n", i);
    if (fclose(out))
        return nullptr;
    return lex::file_get(path, strlen(path));
}

int main(int argc, char **argv)
{
    if (argc != 4)
        return fail("usage: tokens-release-test FILE OTHER SCRATCH-PREFIX");
    char kept_path[512], changed_path[512], removed_path[512];
    snprintf(kept_path, sizeof kept_path, "%s-kept.cpp", argv[3]);
    snprintf(changed_path, sizeof changed_path, "%s-changed.cpp", argv[3]);
    snprintf(removed_path, sizeof removed_path, "%s-removed.cpp", argv[3]);
    char fifo_path[512];
    snprintf(fifo_path, sizeof fifo_path, "%s-fifo.cpp", argv[3]);
    remove(fifo_path);
    port::intern_init();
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

    /* three more: one left alone, one that grows and one that is removed
       once their bytes are given back */
    const lex::File *kept = scratch_file(kept_path);
    const lex::File *changed = scratch_file(changed_path);
    const lex::File *removed = scratch_file(removed_path);
    const lex::File *replaced = scratch_file(fifo_path);
    if (!kept || !changed || !removed || !replaced)
        return fail("the scratch files are not written and read");
    lex::cache_contents_release();
    {
        FILE *more = fopen(changed_path, "ab");
        if (!more || fputs("extern int added;\n", more) < 0 || fclose(more))
            return fail("the scratch file is not appended to");
        if (remove(removed_path))
            return fail("the scratch file is not removed");
#if !defined(_WIN32)
        /* a FIFO in a file's place, with no writer: opening it would block */
        if (remove(fifo_path) || mkfifo(fifo_path, 0600))
            return fail("the scratch file is not replaced by a FIFO");
#else
        if (remove(fifo_path))
            return fail("the scratch file is not removed");
#endif
        if (!lex::file_bytes_need(kept) || kept->text_lost ||
            memcmp(kept->src, "extern int scratch_line_0;\n", 27) != 0)
            return fail("an unchanged file's bytes were not read again");
        /* never other text: blanks, the line ends where the caller says */
        static const uint32_t ends[2] = {26, 53};
        for (const lex::File *lost : {changed, removed, replaced}) {
            if (lex::file_bytes_need(lost, ends, 2) || !lost->text_lost)
                return fail("a changed or removed file was read again");
            for (uint32_t i = 0; i < lost->size; i++) {
                char expected = ' ';
                if (i == 26 || i == 53)
                    expected = '\n';
                if (lost->src[i] != expected)
                    return fail("a lost file's text is not blank lines");
            }
            if (lex::file_bytes_need(lost))
                return fail("a lost file's text came back");
        }
        remove(kept_path);
        remove(changed_path);
        remove(fifo_path);
    }
    {
        /* a file with digit separators: its copy with other tokens has the
           cached file's own bytes, and they come back for the copy too */
        FILE *out = fopen(kept_path, "wb");
        if (!out)
            return fail("the file with separators is not written");
        for (int i = 0; i < 600; i++)
            fprintf(out, "int separated_%d = 1'000;\n", i);
        if (fclose(out))
            return fail("the file with separators is not written");
        const lex::File *plain = lex::file_get(kept_path, strlen(kept_path));
        if (!plain)
            return fail("the file with separators is not read");
        const lex::File *joined = lex::file_digit_separators_join(plain, {});
        if (joined == plain)
            return fail("the separators were not joined");
        lex::cache_contents_release();
        if (!lex::file_bytes_need(joined) || joined->text_lost ||
            memcmp(joined->src, "int separated_0 = 1'000;\n", 25) != 0)
            return fail("the bytes of a file with separators were lost");
        remove(kept_path);
    }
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
