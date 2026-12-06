/* vcc preprocessor: the -E printer: spacing, line markers, comments and the output buffer */
#include <array>
#include "common/literal.h"
#include "pp-internal.h"
#include <ctype.h>

namespace pp
{

/* ---------------- -E text ---------------- */

/* the -E buffer of this thread's last pp, kept for the next one (no unmap, no page faults) */
_Thread_local char *output_spare;
_Thread_local size_t output_spare_capacity;

VPRIV void output_reserve(pp::Context *p, size_t n)
{
    size_t nc;
    char *np;

    if (p->output_length + n <= p->output_capacity) [[likely]]
        return;
    if (!p->output && pp::output_spare && pp::output_spare_capacity >= n) {
        p->output = pp::output_spare,
        p->output_capacity = pp::output_spare_capacity;
        pp::output_spare = nullptr, pp::output_spare_capacity = 0;
        return;
    }
    if (p->output_capacity) {
        nc = p->output_capacity * 2;
    } else {
        nc = 1u << 24;
    }
    while (nc < p->output_length + n)
        nc *= 2;
    np = static_cast<char *>(pp::address_space_reserve(nc));
    if (p->output) {
        memcpy(np, p->output, p->output_length);
        munmap(p->output, p->output_capacity);
    }
    p->output = np;
    p->output_capacity = nc;
}
/* an identifier's \\u/\\U escapes as UTF-8, in place (never longer), as clang -E */
static __attribute__((noinline, cold)) size_t identifier_ucn_to_utf8(char *s,
                                                                     size_t n)
{
    size_t o = 0;

    for (size_t i = 0; i < n;) {
        unsigned d;
        if (s[i] == '\\' && i + 1 < n) {
            if (s[i + 1] == 'u') {
                d = 4;
            } else if (s[i + 1] == 'U') {
                d = 8;
            } else {
                d = 0;
            }
        } else {
            d = 0;
        }
        uint32_t c = 0;

        if (!d || i + 2 + d > n) {
            s[o++] = s[i++];
            continue;
        }
        for (unsigned k = 0; k < d; k++) {
            char h = s[i + 2 + k];

            uint32_t selected;
            if (h <= '9') {
                selected = static_cast<uint32_t>(h - '0');
            } else {
                selected = static_cast<uint32_t>((h | 32) - 'a' + 10);
            }
            c = c << 4 | static_cast<uint32_t>(selected);
        }
        i += 2 + d;
        if (c < 0x80) {
            s[o++] = static_cast<char>(c);
        } else if (c < 0x800) {
            s[o++] = static_cast<char>(0xc0 | c >> 6);
            s[o++] = static_cast<char>(0x80 | (c & 63));
        } else if (c < 0x10000) {
            s[o++] = static_cast<char>(0xe0 | c >> 12);
            s[o++] = static_cast<char>(0x80 | (c >> 6 & 63));
            s[o++] = static_cast<char>(0x80 | (c & 63));
        } else {
            s[o++] = static_cast<char>(0xf0 | c >> 18);
            s[o++] = static_cast<char>(0x80 | (c >> 12 & 63));
            s[o++] = static_cast<char>(0x80 | (c >> 6 & 63));
            s[o++] = static_cast<char>(0x80 | (c & 63));
        }
    }
    return o;
}
VPRIV void output_newline(pp::Context *p)
{
    if (p->recording.on &&
        !p->recording.levels[p->recording.level_count - 1].text_started)
        [[unlikely]]
        pp::header_cache_text_start(p, 1);
    pp::output_append_character(p, '\n');
}

/* clang's WriteLineInfo: "# N "file" flags" on a line of its own */
static __attribute__((cold, noinline)) void
line_marker_write(pp::Context *p, uint32_t line, const char *extra)
{
    std::array<char, 16> b;
    int n = snprintf(b.data(), sizeof(b), "# %u \"", line);

    if (p->output_column || p->directive_on_line)
        pp::output_newline(p);
    for (int i = 0; i < n; i++)
        pp::output_append_character(p, b[static_cast<size_t>(i)]);
    for (uint32_t i = 0; i < p->marker_file_name_length;
         i++) { /* llvm's write_escaped */
        auto c = static_cast<unsigned char>(p->marker_file_name[i]);

        if (c == '\\' || c == '"')
            pp::output_append_character(p, '\\'),
                pp::output_append_character(p, static_cast<char>(c));
        else if (c == '\t')
            pp::output_append_character(p, '\\'),
                pp::output_append_character(p, 't');
        else if (c == '\n')
            pp::output_append_character(p, '\\'),
                pp::output_append_character(p, 'n');
        else if (c < 32 || c > 126) {
            pp::output_append_character(p, '\\');
            pp::output_append_character(p, static_cast<char>('0' + (c >> 6)));
            pp::output_append_character(p,
                                        static_cast<char>('0' + (c >> 3 & 7)));
            pp::output_append_character(p, static_cast<char>('0' + (c & 7)));
        } else
            pp::output_append_character(p, static_cast<char>(c));
    }
    pp::output_append_character(p, '"');
    while (*extra)
        pp::output_append_character(p, *extra++);
    if (p->marker_is_system)
        pp::output_append_character(p, ' '),
            pp::output_append_character(p, '3');
    if (p->marker_is_system == 2)
        pp::output_append_character(p, ' '),
            pp::output_append_character(p, '4');
    pp::output_newline(p);
    p->output_column = 0, p->directive_on_line = 0;
}

static void line_marker_file_set(pp::Context *p, const char *name, uint8_t sys)
{
    p->marker_file_name = name;
    p->marker_file_name_length = static_cast<uint32_t>(strlen(name));
    p->marker_is_system = sys;
}

/* the predefined macros before the command line: clang's <built-in> has a
 * line for each, and the command line's marker is 3 lines after (1 with -undef) */
VPRIV void line_marker_builtin_count(pp::Context *p)
{
    uint32_t n = 0;

    if (p->marker_predefine_count)
        return;
    for (auto pg : p->macro_directory) {
        for (uint32_t k = 0; pg && k < PP_MACRO_PAGE_SIZE; k++) {
            const auto *m = reinterpret_cast<const pp::Macro *>(
                pg[k] & ~static_cast<uintptr_t>(1));

            n += m && m->kind != pp::PP_MACRO_BUILTIN;
        }
    }
    p->marker_predefine_count = n + 1;
}

/* <built-in>'s command line, after the predefined macros */
static __attribute__((cold, noinline)) void
line_marker_builtin_block_write(pp::Context *p)
{
    pp::line_marker_builtin_count(p);
    p->marker_builtin_printed = 1;
    pp::output_line_move(
        p, p->marker_predefine_count - 1 + (p->options->markers == 2 ? 1 : 3),
        false);
    pp::line_marker_file_set(p, "<command line>", 0);
    pp::line_marker_write(p, 1, " 1");
    pp::line_marker_file_set(p, "<built-in>", 0);
    pp::line_marker_write(p, 1, " 2");
    p->output_line = 1;
    p->marker_builtin_line =
        1; /* <built-in>'s line where -imacros/-include start */
    for (unsigned i = 0; i < p->options->predef_incl; i++)
        p->marker_builtin_line += p->options->predef[i] == '\n';
}

/* a file entered: its marker (after the #include's line was moved to) */
VPRIV void line_marker_file_enter(pp::Context *p, const pp::FileEntry *e)
{
    pp::line_marker_file_set(p, e->spelled_path, e->is_system);
    p->output_line = 1;
    pp::line_marker_write(p, 1, " 1");
}

/* #line N ["file"] / # N "file": clang's FileChanged(RenameFile) */
VPRIV void line_marker_file_rename(pp::Context *p, const char *name,
                                   uint32_t nlen, uint32_t line)
{
    if (name)
        p->marker_file_name = name, p->marker_file_name_length = nlen;
    p->output_line = line;
    pp::line_marker_write(p, line, "");
}

/* clang's PrintPPOutputPPCallbacks::MoveToLine (-P: MinimizeWhitespace off) */
VPRIV bool output_line_move(pp::Context *p, uint32_t line, bool req)
{
    bool nl = false;

    if ((req && p->output_column) || p->directive_on_line) {
        pp::output_newline(p);
        nl = true;
        p->output_line++;
        p->output_column = 0, p->directive_on_line = 0;
    }
    if (p->output_line == line)
        ;
    else if (p->markers_on) [[unlikely]] {
        if (line - p->output_line <= 8)
            for (uint32_t i = p->output_line; i < line; i++)
                pp::output_newline(p);
        else
            pp::line_marker_write(p, line, "");
        nl = true;
    } else if (!nl && line - p->output_line == 1)
        pp::output_newline(p), nl = true;
    else if (!nl && p->output_column)
        pp::output_newline(p), nl = true;
    if (nl)
        p->output_column = 0, p->directive_on_line = 0;
    p->output_line = line;
    return nl;
}

/* FileChanged: entering a file from an #include in `from` moves to its line,
 * leaving it puts the output on the line after (clang's IncludeLoc) */
VPRIV void output_file_change(pp::Context *p, const pp::pp_context *from,
                              int enter)
{
    uint32_t l = 1;

    if (!p->output_text_mode)
        return;
    if (p->markers_on) [[unlikely]] {
        const pp::FileEntry *e;

        if (from && from->lex_file == &p->builtin_file) {
            if (!p->marker_builtin_printed)
                pp::line_marker_builtin_block_write(p);
            /* clang's <built-in> after the command line: a line per -include, 2 per -imacros */
            l = pp::location_line(p,
                                  from->location +
                                      from->lexed_tokens[from->index - 1].off) -
                p->marker_builtin_line + 1 + !enter;
            if (enter)
                pp::output_line_move(p, l, false);
            if (!enter) {
                pp::line_marker_file_set(p, "<built-in>", 0);
                p->output_line = l;
                pp::line_marker_write(p, l, " 2");
            }
            return; /* enter: the -include line is the current one */
        }
        if (!enter && !p->marker_builtin_printed)
            pp::line_marker_builtin_block_write(p); /* <built-in> ends */
        if (from && from->type == pp::PP_CONTEXT_FILE && from->index)
            l = pp::location_line(
                p, from->location + from->lexed_tokens[from->index - 1].off);
        if (enter) {
            pp::output_line_move(p, l, false);
            return; /* the marker when the file is known (pp_line_marker_file_enter) */
        }
        e = &p->files[from->file_index];
        pp::line_marker_file_set(p, e->spelled_path, e->is_system);
        if (from->index) {
            uint32_t pl;
            const char *pn = pp::location_presumed_name(
                p, from->file_index,
                from->location + from->lexed_tokens[from->index - 1].off, &pl);

            if (pn != e->name)
                p->marker_file_name = pn, p->marker_file_name_length = pl;
            l++;
        }
        p->output_line = l;
        pp::line_marker_write(p, l, " 2");
        return;
    }
    if (from && from->type == pp::PP_CONTEXT_FILE && from->index)
        l = pp::location_line(p, from->location +
                                     from->lexed_tokens[from->index - 1].off);
    else if (enter)
        return;
    if (enter) {
        if (from->lex_file != &p->builtin_file || from->index)
            pp::output_line_move(p, l, false);
        p->output_line = 1;
    } else {
        if (from && from->type == pp::PP_CONTEXT_FILE && from->index) {
            p->output_line = l + 1;
        } else {
            p->output_line = 1;
        }
    }
    if (p->output_column || p->directive_on_line) { /* startNewLineIfNeeded */
        pp::output_newline(p);
        p->output_column = 0, p->directive_on_line = 0;
    }
}

/* -C: the start of the line after s (past a directive's tokens): a block
 * comment that starts on the line continues it */
VPRIV const char *comment_line_end(const char *s)
{
    for (;;) {
        if (*s == '\n')
            return s + 1;
        if (!*s)
            return s; /* the end: files are zero padded */
        if (s[0] == '/' && s[1] == '*') {
            for (s += 2; *s && !(s[0] == '*' && s[1] == '/'); s++)
                ;
            if (*s) {
                s += 2;
            } else {
                s += 0;
            }
        } else if (s[0] == '\\' && s[1] == '\n') {
            s += 2;
        } else if (s[0] == '\\' && s[1] == '\r' && s[2] == '\n') {
            s += 3;
        } else if (s[0] == '/' && s[1] == '/') {
            for (; *s && *s != '\n'; s++)
                if (s[0] == '\\' && s[1] == '\n')
                    s++;
        } else {
            s++;
        }
    }
}

/* -C: a comment token [s, e) of file context c, printed as clang does */
static void comment_print(pp::Context *p, const pp::pp_context *c,
                          const char *s, const char *e)
{
    const char *b = s;
    bool sol, space;
    unsigned col;

    while (b > c->source &&
           (b[-1] == ' ' || b[-1] == '\t' || b[-1] == '\f' || b[-1] == '\v'))
        b--;
    sol = b == c->source || b[-1] == '\n' || p->comment_starts_line;
    p->comment_starts_line = 0;
    space = b != s;
    for (col = 1;
         s - col >= c->source && s[-static_cast<ptrdiff_t>(col)] != '\n'; col++)
        ;
    if (sol || p->directive_on_line) {
        uint32_t line = pp::location_line(
            p, c->location + static_cast<uint32_t>(s - c->source));

        if (pp::output_line_move(p, line, p->directive_on_line) ||
            (sol && line == 1)) {
            pp::output_reserve(p, col);
            for (; col > 1; col--)
                p->output[p->output_length++] = ' ';
        } else if (space) {
            pp::output_append_character(p, ' ');
        }
    } else if (space ||
               (p->output_column && p->previous_kind == lex::LEX_TOKEN_SLASH &&
                p->previous_end != s)) {
        pp::output_append_character(p, ' ');
    }
    pp::output_append(p, s, static_cast<size_t>(e - s));
    for (const char *q = s; q < e; q++)
        p->output_line += *q == '\n';
    p->output_column = 1, p->line_start_name_active = 0;
    p->previous_kind = lex::LEX_TOKEN_EOF, p->previous_end = e;
}

/* -C: print the comments of file context c from its position up to upto */
VPRIV void comments_flush(pp::Context *p, pp::pp_context *c, const char *upto)
{
    const char *s = p->files[c->file_index].comment_position;

    if (!s || upto <= s) {
        if (s && upto > s)
            p->files[c->file_index].comment_position = upto;
        return;
    }
    while (s < upto) {
        if (s[0] == '/' && s[1] == '*') {
            const char *e = s + 2;

            while (e < upto && !(e[0] == '*' && e[1] == '/'))
                e++;
            if (e >= upto)
                break;
            pp::comment_print(p, c, s, e + 2);
            s = e + 2;
        } else if (s[0] == '/' && s[1] == '/') {
            const char *e = s;

            for (; e < upto && *e != '\n'; e++)
                if (e[0] == '\\' && e[1] == '\n')
                    e++;
            if (e > upto)
                e = upto;
            while (e > s && (e[-1] == '\r'))
                e--;
            pp::comment_print(p, c, s, e);
            s = e;
        } else if (*s == '"' || *s == '\'') {
            char q = *s++;

            while (s < upto && *s != q && *s != '\n') {
                if (*s == '\\') {
                    s += 2;
                } else {
                    s += 1;
                }
            }
            s++;
        } else {
            s++;
        }
    }
    p->files[c->file_index].comment_position = upto;
}

/* -C: the file context's comments up to the end of token rp are dropped (macro arguments) */
VPRIV void comments_skip_to(pp::Context *p, const pp::ptok *rp)
{
    pp::pp_context *fc = &p->contexts[p->context_depth - 1];

    if (fc->type == pp::PP_CONTEXT_FILE && rp->s >= fc->source &&
        rp->s < fc->source + fc->lex_file->size &&
        p->files[fc->file_index].comment_position &&
        p->files[fc->file_index].comment_position < rp->s)
        p->files[fc->file_index].comment_position = rp->s + rp->len;
}

/* clang's TokenConcatenation::AvoidConcat: would prev followed by t, unspaced, lex differently? */
static bool output_avoids_concatenation(const pp::Context *p, const pp::ptok *t,
                                        char fc)
{
    switch (p->previous_kind) {
    case lex::LEX_TOKEN_AMPERSAND:
    case lex::LEX_TOKEN_PLUS:
    case lex::LEX_TOKEN_MINUS:
    case lex::LEX_TOKEN_SLASH:
    case lex::LEX_TOKEN_LESS:
    case lex::LEX_TOKEN_GREATER:
    case lex::LEX_TOKEN_PIPE:
    case lex::LEX_TOKEN_PERCENT:
    case lex::LEX_TOKEN_STAR:
    case lex::LEX_TOKEN_EXCLAMATION:
    case lex::LEX_TOKEN_LESS_LESS:
    case lex::LEX_TOKEN_GREATER_GREATER:
    case lex::LEX_TOKEN_CARET:
    case lex::LEX_TOKEN_EQUAL:
        if (t->kind == lex::LEX_TOKEN_EQUAL ||
            t->kind == lex::LEX_TOKEN_EQUAL_EQUAL)
            return true;
        break;
    }
    switch (p->previous_kind) {
    case lex::LEX_TOKEN_IDENTIFIER:
        if (t->kind == lex::LEX_TOKEN_NUMBER)
            return fc != '.';
        if (t->kind == lex::LEX_TOKEN_IDENTIFIER ||
            (t->kind >= lex::LEX_TOKEN_WIDE_CHARACTER &&
             t->kind <= lex::LEX_TOKEN_UTF32_CHARACTER) ||
            (t->kind >= lex::LEX_TOKEN_WIDE_STRING &&
             t->kind <= lex::LEX_TOKEN_UTF32_STRING))
            return true;
        return (t->kind == lex::LEX_TOKEN_CHARACTER ||
                t->kind == lex::LEX_TOKEN_STRING) &&
               p->previous_is_wide_prefix;
    case lex::LEX_TOKEN_NUMBER:
        return pp::character_is_identifier(static_cast<unsigned char>(fc)) ||
               fc == '.' || fc == '+' || fc == '-' || fc == '\\';
    case lex::LEX_TOKEN_PERIOD:
        return (fc == '.' && p->previous_after_period) ||
               (fc >= '0' && fc <= '9');
    case lex::LEX_TOKEN_AMPERSAND:
        return fc == '&';
    case lex::LEX_TOKEN_PLUS:
        return fc == '+';
    case lex::LEX_TOKEN_MINUS:
        return fc == '-' || fc == '>';
    case lex::LEX_TOKEN_SLASH:
        return fc == '*' || fc == '/';
    case lex::LEX_TOKEN_LESS:
        return fc == '<' || fc == ':' || fc == '%';
    case lex::LEX_TOKEN_GREATER:
        return fc == '>';
    case lex::LEX_TOKEN_PIPE:
        return fc == '|';
    case lex::LEX_TOKEN_PERCENT:
        return fc == '>' || fc == ':';
    case lex::LEX_TOKEN_COLON:
        return fc == '>';
    case lex::LEX_TOKEN_HASH:
        return fc == '#' || fc == '@' || fc == '%';
    default:
        return false;
    }
}

/* the expansion column of t (1-based, bytes) */
VPRIV __attribute__((noinline)) unsigned token_column(const pp::Context *p,
                                                      uint32_t loc)
{
    const char *s, *b;

    {
        uint32_t lo = 0, hi = p->file_count;

        while (hi - lo > 1) {
            uint32_t mid = (lo + hi) / 2;

            if (p->files[mid].location_base <= loc)
                lo = mid;
            else
                hi = mid;
        }
        while (lo > 0 && !p->files[lo].lex_file)
            lo--;
        if (!p->file_count || !p->files[lo].lex_file ||
            loc - p->files[lo].location_base > p->files[lo].lex_file->size)
            return 1;
        b = p->files[lo].lex_file->src;
        s = b + (loc - p->files[lo].location_base);
    }
    for (unsigned c = 1;; c++)
        if (s == b || s[-1] == '\n' || s[-1] == 0)
            return c;
        else
            s--;
}

/*
 * #pragma message, GCC warning, GCC error: clang -E prints them from the message they carry (its
 * PragmaMessage callback): the string literals concatenated and decoded, then '\\', '"' and what is
 * not printable as octal escapes, in the form message("...") or GCC warning "...".  s/n: the
 * directive's text after '#'; the line in out (at most cap bytes), its length; 0: not such a pragma
 * or not plain string literals (printed as it is).
 */
static __attribute__((noinline, cold)) size_t
pragma_message_render(const char *s, size_t n, char *out, size_t cap)
{
    const char *e = s + n, *kind;
    size_t o;
    bool paren = false, any = false;

#define PM_WS()                                                                \
    while (s < e && (*s == ' ' || *s == '\t'))                                 \
    s++
#define PM_WORD(w)                                                             \
    (e - s >= (ptrdiff_t)sizeof(w) - 1 && !memcmp(s, w, sizeof(w) - 1) &&      \
     (e - s == (ptrdiff_t)sizeof(w) - 1 || s[sizeof(w) - 1] == ' ' ||          \
      s[sizeof(w) - 1] == '\t' || s[sizeof(w) - 1] == '(' ||                   \
      s[sizeof(w) - 1] == '"') &&                                              \
     (s += sizeof(w) - 1))
    PM_WS();
    if (!PM_WORD("pragma"))
        return 0;
    PM_WS();
    if (PM_WORD("message")) {
        kind = "pragma message(\"";
    } else if (PM_WORD("GCC")) {
        PM_WS();
        if (PM_WORD("warning"))
            kind = "pragma GCC warning \"";
        else if (PM_WORD("error"))
            kind = "pragma GCC error \"";
        else
            return 0;
    } else {
        return 0;
    }
    PM_WS();
    if (s < e && *s == '(')
        paren = true, s++;
    o = strlen(kind);
    if (o + 8 > cap)
        return 0;
    memcpy(out, kind, o);
    for (;;) {
        PM_WS();
        if (s >= e || *s != '"')
            break;
        any = true;
        for (s++; s < e && *s != '"'; s++) {
            unsigned ch = static_cast<unsigned char>(*s);

            if (ch == '\\' && s + 1 < e) {
                ch = static_cast<unsigned char>(*++s);
                switch (ch) {
                case 'n':
                    ch = '\n';
                    break;
                case 't':
                    ch = '\t';
                    break;
                case 'r':
                    ch = '\r';
                    break;
                case 'a':
                    ch = 7;
                    break;
                case 'b':
                    ch = 8;
                    break;
                case 'f':
                    ch = 12;
                    break;
                case 'v':
                    ch = 11;
                    break;
                case 'e':
                    ch = 27;
                    break;
                case 'x': {
                    unsigned v = 0;

                    while (s + 1 < e &&
                           isxdigit(static_cast<unsigned char>(s[1])))
                        s++, v = v * 16 +
                                 static_cast<unsigned>(
                                     isdigit(static_cast<unsigned char>(*s))
                                         ? *s - '0'
                                         : (*s | 32) - 'a' + 10);
                    ch = v & 255;
                    break;
                }
                default:
                    if (ch >= '0' && ch <= '7') {
                        unsigned v = ch - '0';

                        for (int k = 0;
                             k < 2 && s + 1 < e && s[1] >= '0' && s[1] <= '7';
                             k++)
                            v = v * 8 + static_cast<unsigned>(*++s - '0');
                        ch = v & 255;
                    } else if (ch == 'u' || ch == 'U') {
                        /* a universal character name: its UTF-8 bytes */
                        unsigned v = 0, nd = ch == 'u' ? 4 : 8;
                        std::array<unsigned char, 4> u8;
                        int nu;

                        for (unsigned k = 0; k < nd; k++, s++) {
                            if (s + 1 >= e ||
                                !isxdigit(static_cast<unsigned char>(s[1])))
                                return 0;
                            unsigned int selected;
                            if (isdigit(static_cast<unsigned char>(s[1]))) {
                                selected =
                                    static_cast<unsigned int>(s[1] - '0');
                            } else {
                                selected = static_cast<unsigned int>(
                                    (s[1] | 32) - 'a' + 10);
                            }
                            v = v * 16 + static_cast<unsigned>(selected);
                        }
                        if (v < 0x80) {
                            nu = 1;
                        } else if (v < 0x800) {
                            nu = 2;
                        } else if (v < 0x10000) {
                            nu = 3;
                        } else {
                            nu = 4;
                        }
                        if (v > 0x10ffff ||
                            o + static_cast<size_t>(4 * nu) + 4 > cap)
                            return 0;
                        if (nu == 1)
                            u8[0] = static_cast<unsigned char>(v);
                        else {
                            for (int k = nu - 1; k > 0; k--, v >>= 6)
                                u8[static_cast<size_t>(k)] =
                                    static_cast<unsigned char>(0x80 | (v & 63));
                            u8[0] =
                                static_cast<unsigned char>((0xf00u >> nu) | v);
                        }
                        for (int k = 0; k < nu - 1; k++) {
                            out[o++] = '\\';
                            out[o++] = static_cast<char>(
                                '0' + (u8[static_cast<size_t>(k)] >> 6 & 7));
                            out[o++] = static_cast<char>(
                                '0' + (u8[static_cast<size_t>(k)] >> 3 & 7));
                            out[o++] = static_cast<char>(
                                '0' + (u8[static_cast<size_t>(k)] & 7));
                        }
                        ch = u8[static_cast<size_t>(nu - 1)];
                    }
                    break;
                }
            }
            if (o + 6 > cap)
                return 0;
            if (ch >= 32 && ch < 127 && ch != '\\' && ch != '"') {
                out[o++] = static_cast<char>(ch);
            } else {
                out[o++] = '\\';
                out[o++] = static_cast<char>('0' + (ch >> 6 & 7));
                out[o++] = static_cast<char>('0' + (ch >> 3 & 7));
                out[o++] = static_cast<char>('0' + (ch & 7));
            }
        }
        if (s >= e)
            return 0;
        s++;
    }
    PM_WS();
    if (!any || (paren && (s >= e || *s++ != ')')))
        return 0;
    PM_WS();
    if (s != e || o + 3 > cap)
        return 0;
    out[o++] = '"';
    if (kind[7] == 'm')
        out[o++] = ')';
    return o;
#undef PM_WS
#undef PM_WORD
}

/* the token as clang -E -P prints it */
static inline void token_render(pp::Context *p, const pp::ptok *t)
{
    bool sol = t->kind == pp::PP_TOKEN_KIND_DIRECTIVE_LINE ||
               (t->flags & lex::LEX_TOKEN_FLAG_LINE_START);
    size_t l;
    const char *sp;
    char fc;

    if ((p->output_text_mode > 1) &&
        t->kind != pp::PP_TOKEN_KIND_DIRECTIVE_LINE) [[unlikely]] {
        pp::pp_context *fc2 = &p->contexts[p->context_depth - 1];

        if (fc2->type == pp::PP_CONTEXT_FILE &&
            !(t->flags & pp::PP_TOKEN_FLAG_FROM_MACRO) &&
            p->files[fc2->file_index].comment_position &&
            t->s >= p->files[fc2->file_index].comment_position &&
            t->s < fc2->source + fc2->lex_file->size) {
            pp::comments_flush(p, fc2, t->s);
            p->files[fc2->file_index].comment_position = t->s + t->len;
        }
        p->comment_starts_line =
            0; /* taken by a comment printed now, else by this token */
    }
    if (p->recording.on &&
        !p->recording.levels[p->recording.level_count - 1].text_started)
        [[unlikely]] {
        if (!sol)
            PP_HEADER_CACHE_REGION_REJECT(
                p); /* its separator depends on what was printed before */
        pp::header_cache_text_start(p, sol);
    }
    if (t->kind == pp::PP_TOKEN_KIND_DIRECTIVE_LINE && t->id) {
        /* an assembler line passed through: tokens, so indented as clang does */
        unsigned c = pp::token_column(p, t->loc);

        pp::output_line_move(p, pp::location_line(p, t->loc),
                             p->directive_on_line);
        pp::output_reserve(p, t->len + c + 2);
        if (!p->output_column)
            for (p->output[p->output_length++] = ' '; c > 2; c--)
                p->output[p->output_length++] = ' ';
        else
            p->output[p->output_length++] = ' ';
        p->output[p->output_length++] = '#';
        memcpy(p->output + p->output_length, t->s, t->len);
        p->output_length += t->len;
        p->output_column = 1, p->line_start_name_active = 0;
        p->previous_kind = lex::LEX_TOKEN_EOF, p->previous_end = nullptr;
        return;
    }
    if (t->kind == pp::PP_TOKEN_KIND_DIRECTIVE_LINE) {
        uint32_t line = pp::location_line(p, t->loc);

        /* clang prints "assume_nonnull end" at the line of what it printed last */
        if (t->len == 31 &&
            !memcmp(t->s, "pragma clang assume_nonnull end", 31))
            line = p->output_line;
        pp::output_line_move(p, line, true);
        pp::output_reserve(p, 4 * t->len + 32);
        p->output[p->output_length++] = '#';
        size_t mn;
        if (t->len > 8 && memchr(t->s, '"', t->len)) {
            mn = pp::pragma_message_render(
                t->s, t->len, p->output + p->output_length, 4 * t->len + 30);
        } else {
            mn = 0;
        }

        if (mn) {
            p->output_length += mn;
        } else {
            memcpy(p->output + p->output_length, t->s, t->len);
            p->output_length += t->len;
        }
        p->output_column = 1, p->directive_on_line = 1,
        p->line_start_name_active = 0;
        p->previous_kind = lex::LEX_TOKEN_EOF, p->previous_end = nullptr;
        return;
    }
    fc = t->s[0]; /* a token never starts with a splice */
    if (p->embed_space_pending && !p->directive_on_line) [[unlikely]] {
        /* after #embed's data clang prints the next token after one space, on the same line */
        p->embed_space_pending = (t->flags & pp::PP_TOKEN_FLAG_EMBED_END) != 0;
        if (p->embed_tail !=
            1) /* after the bytes one space, after suffix()/if_empty() none */
            pp::output_append_character(p, ' ');
        if (p->embed_tail)
            p->embed_tail--;
        goto spaced;
    }
    p->embed_space_pending = (t->flags & pp::PP_TOKEN_FLAG_EMBED_END) != 0;
    if (sol || p->directive_on_line) {
        /* HandleWhitespaceBeforeTok: indented to its column if it starts a new line */
        uint32_t loc;
        if (p->line_start_name_active) {
            loc = p->line_start_location;
        } else if (p->contexts[p->context_depth - 1].type !=
                   pp::PP_CONTEXT_FILE) {
            loc = p->expansion_location;
        } else {
            loc = t->loc;
        }
        uint32_t line = pp::location_line(p, loc);
        unsigned c = pp::token_column(p, loc);
        /* clang's leading space: not the line break before a token in column 1 */
        bool space = (t->flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE) &&
                     (p->line_start_name_active || c > 1) &&
                     p->previous_end != t->s;

        if (pp::output_line_move(p, line, p->directive_on_line) ||
            (sol && line == 1)) {
            if (c == 1 && space)
                c = 2; /* after an empty expansion in column 1 */
            pp::output_reserve(p, c + 1);
            if (c <= 1 && t->kind == lex::LEX_TOKEN_HASH)
                p->output[p->output_length++] = ' ';
            for (; c > 1; c--)
                p->output[p->output_length++] = ' ';
        } else if (space || (p->output_column && p->previous_end != t->s &&
                             p->previous_kind != lex::LEX_TOKEN_EOF &&
                             pp::output_avoids_concatenation(p, t, fc))) {
            pp::output_append_character(p, ' ');
        }
    } else if (((t->flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE) &&
                p->previous_end != t->s) ||
               (p->output_column && p->previous_end != t->s &&
                p->previous_kind != lex::LEX_TOKEN_EOF &&
                pp::output_avoids_concatenation(p, t, fc))) {
        pp::output_append_character(p, ' ');
    }
spaced:
    pp::output_reserve(p, t->len);
    sp = pp::token_spell(t, p->output + p->output_length, &l);
    if (sp != p->output + p->output_length)
        memcpy(p->output + p->output_length, sp, l);
    if (t->kind == lex::LEX_TOKEN_IDENTIFIER && !p->options->asm_mode &&
        (memchr(p->output + p->output_length, '\\', l) != nullptr)) [[unlikely]]
        l = pp::identifier_ucn_to_utf8(p->output + p->output_length, l);
    if (t->ctr && p->recording.on) [[unlikely]]
        for (uint16_t r = t->ctr; r;
             r = p->recording.counter_provenance[r].next_run) {
            const pp::HeaderCacheCounterProvenance *c =
                &p->recording.counter_provenance[r];

            if (p->recording.counter_position_count <
                PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX)
                p->recording
                    .counter_positions[p->recording.counter_position_count++] =
                    VCC_LITERAL(pp::HeaderCacheCounterPosition,
                                p->output_length + c->offset, c->length,
                                c->value);
            else
                PP_HEADER_CACHE_REGION_REJECT(p);
        }
    p->line_start_name_active = 0;
    p->previous_after_period = p->previous_kind == lex::LEX_TOKEN_PERIOD;
    p->previous_kind = t->kind;
    p->previous_is_wide_prefix = t->kind == lex::LEX_TOKEN_IDENTIFIER &&
                                 l == 1 && p->output[p->output_length] == 'L';
    if (t->flags & lex::LEX_TOKEN_FLAG_SPLICED) {
        p->previous_end = nullptr;
    } else {
        p->previous_end = t->s + t->len;
    }
    p->output_length += l;
    p->output_column++;
}

int text_render(pp::Context *p, const char **out, size_t *len)
{
    pp::ptok t;

    pp::header_cache_mode_set(p, 1);
    if (p->options->comments) {
        p->output_text_mode = 2;
    } else {
        p->output_text_mode = 1;
    } /* 2: -C */
    p->output_line = 1;
    if (p->options->markers) [[unlikely]] {
        p->markers_on = 1;
        pp::line_marker_file_set(p, p->files[0].spelled_path,
                                 p->files[0].is_system);
        pp::line_marker_write(p, 1, "");
        pp::line_marker_file_set(p, "<built-in>", 0);
        pp::line_marker_write(p, 1, " 1");
        p->marker_is_system = 1;
        pp::line_marker_write(p, 1, "");
    }
    if (p->options->asm_mode)
        p->header_cache_on = 0; /* cached text is C-spaced */
    for (;;) {
        pp::token_next_resetting_temporary(p, &t);
        if (p->options->dump_defines && !p->define_events_printed) [[unlikely]]
            pp::macro_define_events_flush(
                p); /* the predefined macros before the first token */
        if (t.kind == lex::LEX_TOKEN_EOF)
            break;
        pp::token_render(p, &t);
    }
    pp::output_append_character(
        p, '\n'); /* clang ends with a newline, also after an empty line */
    if (p->output) {
        *out = p->output;
    } else {
        *out = "";
    }
    *len = p->output_length;
    return p->error_count;
}

} // namespace pp
