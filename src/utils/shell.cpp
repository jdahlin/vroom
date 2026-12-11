/*
 * rsh: kbuild's recipe subset of sh, run in vccd (see shell.h).
 *
 * Two passes: shell_tokenize and parse the whole script into a command list,
 * declining on anything outside the subset, then run it.  printf's output is
 * computed while parsing (its arguments are literals), which is also what
 * lets `printf ... | xargs TOOL` become one TOOL call with the words
 * appended.
 */
#include <stddef.h>
#include <array>
#include "port/fd.h"
#include "common/literal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utils/shell.h"
#include "common/buffer.h"

namespace utils
{

/* ---------------- growable buffers ---------------- */

/* ---------------- tokens ---------------- */

enum {
    ShellTokenWord,
    ShellTokenSemicolon,
    ShellTokenPipe,
    ShellTokenRedirect
};

struct Token {
    int kind;
    bool assign; /* NAME= before any quote */
    char *text;  /* SHELL_TOKEN_WORD: the word, quotes removed (malloc'ed) */
};

struct TokenList {
    utils::Token *tokens;
    int count, capacity;
};

static bool token_push(utils::TokenList *v, int kind, bool assign, char *s)
{
    if (v->count == v->capacity) {
        int cap;
        if (v->capacity) {
            cap = 2 * v->capacity;
        } else {
            cap = 64;
        }
        auto *t = static_cast<utils::Token *>(realloc(
            v->tokens, static_cast<size_t>(cap) * sizeof(utils::Token)));

        if (!t)
            return false;
        v->tokens = t;
        v->capacity = cap;
    }
    v->tokens[v->count++] = VCC_LITERAL(struct utils::Token, kind, assign, s);
    return true;
}

static bool char_is_name(char c, bool first)
{
    return c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (!first && c >= '0' && c <= '9');
}

/* characters that mean more shell than rsh knows, outside quotes */
static bool char_is_unsupported(char c)
{
    return strchr("$`&()<{}*?[]~#!\n\r", c) != nullptr;
}

static bool tokenize(const char *s, utils::TokenList *v)
{
    common::Buffer w = VBUFFER_STICKY_INIT;

    for (;;) {
        bool quoted, assign, in_word;
        size_t name_end;

        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s)
            break;
        if (*s == ';' || *s == '|' || *s == '>') {
            int k;
            if (*s == ';') {
                k = utils::ShellTokenSemicolon;
            } else if (*s == '|') {
                k = utils::ShellTokenPipe;
            } else {
                k = utils::ShellTokenRedirect;
            }

            /* ;; || >> >| are other operators */
            if (s[1] == ';' || s[1] == '|' || s[1] == '>' || s[1] == '&')
                return false;
            if (!utils::token_push(v, k, false, nullptr))
                return false;
            s++;
            continue;
        }
        /* a word: unquoted, '...' and "..." parts up to a blank or operator */
        w.n = 0;
        if (!common::buffer_append(&w, "", 0))
            return false;
        quoted = false;
        name_end = 0;
        assign = false;
        in_word = true;
        while (in_word && *s) {
            char c = *s;

            if (c == '\'') {
                const char *e = strchr(s + 1, '\'');

                if (!e || !common::buffer_append(
                              &w, s + 1, static_cast<size_t>(e - s - 1)))
                    goto fail;
                quoted = true;
                s = e + 1;
            } else if (c == '"') {
                const char *e = s + 1;

                while (*e && *e != '"') {
                    if (*e == '$' || *e == '`' || *e == '\\')
                        goto fail;
                    e++;
                }
                if (!*e || !common::buffer_append(
                               &w, s + 1, static_cast<size_t>(e - s - 1)))
                    goto fail;
                quoted = true;
                s = e + 1;
            } else if (c == '\\') {
                /* \X is X ('\'' in kbuild's saved commands); \newline continues a line */
                if (!s[1] || s[1] == '\n' ||
                    !common::buffer_append(&w, s + 1, 1))
                    goto fail;
                quoted = true;
                s += 2;
            } else if (c == ' ' || c == '\t' || c == ';' || c == '|') {
                in_word = false;
            } else if (c == '>') {
                /* 2>file and the like: an fd number glued to the redirection */
                goto fail;
            } else if (utils::char_is_unsupported(c)) {
                goto fail;
            } else {
                if (!quoted && !assign) {
                    if (c == '=' && name_end == w.n && w.n > 0)
                        assign = true;
                    else if (name_end == w.n &&
                             utils::char_is_name(c, w.n == 0))
                        name_end++;
                }
                if (!common::buffer_append(&w, s, 1))
                    goto fail;
                s++;
            }
        }
        {
            char *word = strdup(w.p);

            if (!word ||
                !utils::token_push(v, utils::ShellTokenWord, assign, word)) {
                free(word);
                goto fail;
            }
        }
    }
    free(w.p);
    return true;
fail:
    free(w.p);
    return false;
}

/* ---------------- commands ---------------- */

enum {
    ShellCommandNop,
    ShellCommandSetE,
    ShellCommandText,
    ShellCommandRm,
    ShellCommandMkdir,
    ShellCommandTool,
    ShellCommandFixdep
};

struct Command {
    int kind;
    char **
        argv; /* SHELL_COMMAND_RM, SHELL_COMMAND_MKDIR: the paths; SHELL_COMMAND_TOOL: the tool's argv (owned array) */
    char **assign;     /* SHELL_COMMAND_TOOL: NAME=VALUE (owned array) */
    const char *redir; /* SHELL_COMMAND_TEXT: > FILE */
    char *text; /* SHELL_COMMAND_TEXT: what echo/printf write (malloc'ed) */
    size_t text_length;
    bool xargs; /* SHELL_COMMAND_TOOL run as printf | xargs: map the status */
};

struct Script {
    utils::Command *commands;
    int count, capacity;
};

static utils::Command *script_command_add(utils::Script *sc)
{
    if (sc->count == sc->capacity) {
        int cap;
        if (sc->capacity) {
            cap = 2 * sc->capacity;
        } else {
            cap = 16;
        }
        auto *c = static_cast<utils::Command *>(realloc(
            sc->commands, static_cast<size_t>(cap) * sizeof(utils::Command)));

        if (!c)
            return nullptr;
        sc->commands = c;
        sc->capacity = cap;
    }
    memset(&sc->commands[sc->count], 0, sizeof(sc->commands[0]));
    return &sc->commands[sc->count++];
}

/* NULL-terminated copy of n token words (the strings stay owned by the tokens) */
static char **words_to_argv(utils::Token *t, int n, common::Buffer *extra)
{
    int nx = 0, i;
    char **v, *p;

    if (extra)
        for (p = extra->p; p && *p;) {
            while (*p == ' ' || *p == '\t' || *p == '\n')
                p++;
            if (!*p)
                break;
            nx++;
            while (*p && *p != ' ' && *p != '\t' && *p != '\n')
                p++;
        }
    v = static_cast<char **>(
        malloc((static_cast<size_t>(n + nx + 1)) * sizeof(*v)));
    if (!v)
        return nullptr;
    for (i = 0; i < n; i++)
        v[i] = t[i].text;
    /* xargs: split printf's output in place (it is ours) */
    if (extra)
        for (p = extra->p; p && *p;) {
            while (*p == ' ' || *p == '\t' || *p == '\n')
                *p++ = 0;
            if (!*p)
                break;
            v[i++] = p;
            while (*p && *p != ' ' && *p != '\t' && *p != '\n')
                p++;
        }
    v[i] = nullptr;
    return v;
}

/* POSIX printf with %s and %% and \n \t \\: the format is reused while arguments remain */
static bool printf_format(utils::Token *a, int n, common::Buffer *out)
{
    const char *fmt = a[0].text;
    int ai = 1;

    if (!common::buffer_append(out, "", 0))
        return false;
    do {
        bool used = false;
        const char *f;

        for (f = fmt; *f; f++) {
            if (*f == '\\') {
                char c;
                if (f[1] == 'n') {
                    c = '\n';
                } else if (f[1] == 't') {
                    c = '\t';
                } else if (f[1] == '\\') {
                    c = '\\';
                } else {
                    c = 0;
                }

                if (!c || !common::buffer_append(out, &c, 1))
                    return false;
                f++;
            } else if (*f == '%') {
                if (f[1] == '%') {
                    if (!common::buffer_append(out, "%", 1))
                        return false;
                } else if (f[1] == 's') {
                    const char *s;
                    if (ai < n) {
                        s = a[ai++].text;
                    } else {
                        s = "";
                    }

                    used = true;
                    if (!common::buffer_append(out, s, strlen(s)))
                        return false;
                } else {
                    return false;
                }
                f++;
            } else if (!common::buffer_append(out, f, 1)) {
                return false;
            }
        }
        if (!used)
            break;
    } while (ai < n);
    return ai >= n;
}

/*
 * One simple command, tokens t[0..n): leading assignments, words, at most
 * one > FILE.  pipe_in: printf's output for the xargs side of a pipe.
 */
static bool command_parse(utils::Token *t, int n, utils::Script *sc,
                          const struct utils::Callbacks *ops,
                          common::Buffer *pipe_in, common::Buffer *pipe_out)
{
    utils::Token w[n > 0 ? n : 1];
    const char *redir = nullptr, *name;
    int nw = 0, nasg = 0, i;
    utils::Command *c;

    for (i = 0; i < n; i++) {
        if (t[i].kind == utils::ShellTokenRedirect) {
            if (redir || i + 1 >= n || t[i + 1].kind != utils::ShellTokenWord)
                return false;
            redir = t[++i].text;
        } else if (t[i].kind != utils::ShellTokenWord) {
            return false;
        } else if (t[i].assign && nw == nasg && !redir) {
            w[nw++] = t[i];
            nasg++;
        } else {
            w[nw++] = t[i];
        }
    }
    if (nw == nasg)
        return false; /* assignments alone, or nothing */
    name = w[nasg].text;
    if (pipe_in) {
        /* the right side of printf | xargs TOOL ... */
        if (nasg || redir || strcmp(name, "xargs") || nw < 2 ||
            w[1].text[0] == '-' || !ops->is_tool(ops->ctx, w[1].text) ||
            strpbrk(pipe_in->p, "'\"\\"))
            return false;
        for (i = 0; pipe_in->p[i] == ' ' || pipe_in->p[i] == '\t' ||
                    pipe_in->p[i] == '\n';
             i++)
            ;
        if (!pipe_in->p[i])
            return false; /* empty input: GNU and BSD xargs differ */
        if (!(c = utils::script_command_add(sc)))
            return false;
        c->kind = utils::ShellCommandTool;
        c->xargs = true;
        c->argv = utils::words_to_argv(w + 1, nw - 1, pipe_in);
        c->assign = utils::words_to_argv(w, 0, nullptr);
        c->text = pipe_in->p; /* the argv strings point into it */
        pipe_in->p = nullptr;
        return c->argv && c->assign;
    }
    if (pipe_out && (strcmp(name, "printf") || nasg || redir))
        return false;
    if (nasg && !ops->is_tool(ops->ctx, name))
        return false; /* VAR=x builtin: rsh only passes env to tools */
    if (!(c = utils::script_command_add(sc)))
        return false;
    if (!strcmp(name, "set")) {
        if (nw != 2 || strcmp(w[1].text, "-e") || redir)
            return false;
        c->kind = utils::ShellCommandSetE;
    } else if (!strcmp(name, ":") || !strcmp(name, "true") ||
               !strcmp(name, "trap")) {
        if (name[0] == 't' &&
            name[1] == 'r') /* trap: signal handlers only; EXIT/0 must run */
            for (int i2 = 2; i2 < nw; i2++)
                if (!strcmp(w[i2].text, "EXIT") || !strcmp(w[i2].text, "0"))
                    return false;
        if (!strcmp(name, "trap") && nw < 3)
            return false;
        if (redir)
            return false; /* : > file creates it */
        c->kind = utils::ShellCommandNop;
    } else if (!strcmp(name, "echo")) {
        common::Buffer b = VBUFFER_STICKY_INIT;

        if (!common::buffer_append(&b, "", 0))
            return false;
        for (i = 1; i < nw; i++) {
            /* dash's echo takes -n and expands backslashes */
            if ((i == 1 && w[i].text[0] == '-') || strchr(w[i].text, '\\') ||
                (i > 1 && !common::buffer_append(&b, " ", 1)) ||
                !common::buffer_append(&b, w[i].text, strlen(w[i].text))) {
                free(b.p);
                return false;
            }
        }
        if (!common::buffer_append(&b, "\n", 1)) {
            free(b.p);
            return false;
        }
        c->kind = utils::ShellCommandText;
        c->text = b.p;
        c->text_length = b.n;
        c->redir = redir;
    } else if (!strcmp(name, "printf")) {
        common::Buffer b = VBUFFER_STICKY_INIT;

        if (nw < 2 || !utils::printf_format(w + 1, nw - 1, &b)) {
            free(b.p);
            return false;
        }
        if (pipe_out) {
            sc->count--; /* no command: its output becomes xargs' words */
            *pipe_out = b;
            return true;
        }
        c->kind = utils::ShellCommandText;
        c->text = b.p;
        c->text_length = b.n;
        c->redir = redir;
    } else if (!strcmp(name, "rm")) {
        if (nw < 2 || strcmp(w[1].text, "-f") || redir)
            return false;
        for (i = 2; i < nw; i++)
            if (w[i].text[0] == '-')
                return false;
        c->kind = utils::ShellCommandRm;
        c->argv = utils::words_to_argv(w + 2, nw - 2, nullptr);
        return c->argv != nullptr;
    } else if (!strcmp(name, "mkdir") || !strcmp(name, "/bin/mkdir")) {
        /* mkdir -p: $(shell mkdir -p $(obj)) in every submake */
        if (nw < 3 || strcmp(w[1].text, "-p") || redir)
            return false;
        for (i = 2; i < nw; i++)
            if (w[i].text[0] == '-' || !w[i].text[0])
                return false;
        c->kind = utils::ShellCommandMkdir;
        c->argv = utils::words_to_argv(w + 2, nw - 2, nullptr);
        return c->argv != nullptr;
    } else if (ops->fixdep && strlen(name) >= 20 &&
               !strcmp(name + strlen(name) - 20, "scripts/basic/fixdep") &&
               (strlen(name) == 20 || name[strlen(name) - 21] == '/') &&
               !port::path_access(name, port::ACCESS_EXEC)) {
        /* fixdep D T CMD > FILE */
        if (nw != 4 || !redir)
            return false;
        c->kind = utils::ShellCommandFixdep;
        c->argv = utils::words_to_argv(w + 1, 3, nullptr);
        c->redir = redir;
        return c->argv != nullptr;
    } else if (ops->is_tool(ops->ctx, name)) {
        if (redir)
            return false;
        c->kind = utils::ShellCommandTool;
        c->argv = utils::words_to_argv(w + nasg, nw - nasg, nullptr);
        c->assign = utils::words_to_argv(w, nasg, nullptr);
        return c->argv && c->assign;
    } else {
        return false;
    }
    return true;
}

static bool script_parse(utils::TokenList *v, utils::Script *sc,
                         const struct utils::Callbacks *ops)
{
    int i = 0;

    while (i < v->count) {
        int a = i, p = -1;

        while (i < v->count &&
               v->tokens[i].kind != utils::ShellTokenSemicolon) {
            if (v->tokens[i].kind == utils::ShellTokenPipe) {
                if (p >= 0)
                    return false; /* only two-stage pipes */
                p = i;
            }
            i++;
        }
        if (i == a)
            return false; /* empty command: a syntax error for sh */
        if (p >= 0) {
            common::Buffer out = VBUFFER_STICKY_INIT;
            bool ok = utils::command_parse(v->tokens + a, p - a, sc, ops,
                                           nullptr, &out) &&
                      utils::command_parse(v->tokens + p + 1, i - p - 1, sc,
                                           ops, &out, nullptr);

            free(out.p);
            if (!ok)
                return false;
        } else if (!utils::command_parse(v->tokens + a, i - a, sc, ops, nullptr,
                                         nullptr)) {
            return false;
        }
        if (i < v->count)
            i++; /* the ; (a trailing one is fine) */
    }
    return sc->count > 0;
}

/* ---------------- running ---------------- */

static bool shell_fd_write_all(int fd, const char *p, size_t n)
{
    while (n) {
        ptrdiff_t r = port::fd_write(fd, p, n);

        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return false;
        p += r;
        n -= static_cast<size_t>(r);
    }
    return true;
}

static void shell_error_report(int fd, const char *a, const char *b,
                               const char *c)
{
    std::array<char, 1024> line;
    int n = snprintf(line.data(), sizeof(line), "%s%s%s\n", a, b, c);

    if (n > 0)
        (void)utils::shell_fd_write_all(fd, line.data(),
                                        n < static_cast<int>(sizeof(line))
                                            ? static_cast<size_t>(n)
                                            : static_cast<int>(sizeof(line)) -
                                                  1);
}

/* "<a><b>': <strerror>" as coreutils (EPERM on a directory: unlink's answer on macOS) */
static void rm_error_report(int fd, const char *a, const char *b, int e)
{
    char m[128] = "': ";

    if (e == EPERM && a[0] == 'r')
        e = EISDIR;
    strlcat(m, strerror(e), sizeof m);
    utils::shell_error_report(fd, a, b, m);
}

static bool path_is_directory(int dir, const char *p)
{
    port::FileStat st;

    return port::path_stat_at(dir, p, &st) == 0 &&
           port::mode_is_directory(st.st_mode);
}

/* mkdir -p: the whole path, then each missing parent from the top (mode 0777 & ~umask) */
static bool directories_create(int dir, const char *path)
{
    std::array<char, 4096> buf;
    size_t n = strlen(path), i;

    if (mkdirat(dir, path, 0777) == 0 ||
        (errno == EEXIST && utils::path_is_directory(dir, path)))
        return true;
    if (errno != ENOENT || n >= sizeof(buf))
        return false;
    memcpy(buf.data(), path, n + 1);
    for (i = 1; i <= n; i++) {
        if (buf[i] != '/' && buf[i])
            continue;
        if (buf[i - 1] == '/')
            continue; /* a//b */
        buf[i] = 0;
        if (mkdirat(dir, buf.data(), 0777) < 0 &&
            !(errno == EEXIST && utils::path_is_directory(dir, buf.data())))
            return false;
        buf[i] = path[i];
    }
    return true;
}

static int script_run(const char *cwd, utils::Script *sc, bool errexit,
                      const int fds[3], const struct utils::Callbacks *ops)
{
    int dir = -1, st = 0, i;

    for (i = 0; i < sc->count; i++) {
        utils::Command *c = &sc->commands[i];

        if ((c->kind == utils::ShellCommandRm ||
             c->kind == utils::ShellCommandMkdir ||
             (c->redir && c->kind != utils::ShellCommandFixdep)) &&
            dir < 0 &&
            (dir = port::fd_open(cwd, port::OPEN_READ | O_DIRECTORY |
                                          port::OPEN_CLOEXEC)) < 0) {
            utils::shell_error_report(fds[2], "sh: cannot open ", cwd, "");
            return 2;
        }
        switch (c->kind) {
        case utils::ShellCommandNop:
            st = 0;
            break;
        case utils::ShellCommandSetE:
            errexit = true;
            st = 0;
            break;
        case utils::ShellCommandText:
            if (c->redir) {
                int fd =
                    port::fd_open_at(dir, c->redir,
                                     port::OPEN_WRITE | port::OPEN_CREATE |
                                         port::OPEN_TRUNC | port::OPEN_CLOEXEC,
                                     0666);

                if (fd < 0) {
                    utils::shell_error_report(
                        fds[2], "sh: cannot create ", c->redir,
                        errno == ENOENT ? ": Directory nonexistent"
                                        : ": Permission denied");
                    st = 2;
                    break;
                }
                if (utils::shell_fd_write_all(fd, c->text, c->text_length)) {
                    st = 0;
                } else {
                    st = 1;
                }
                if (port::fd_close(fd) < 0)
                    st = 1;
            } else {
                if (utils::shell_fd_write_all(fds[1], c->text,
                                              c->text_length)) {
                    st = 0;
                } else {
                    st = 1;
                }
            }
            break;
        case utils::ShellCommandRm:
            st = 0;
            for (char **p = c->argv; *p; p++)
                if (unlinkat(dir, *p, 0) < 0 && errno != ENOENT) {
                    utils::rm_error_report(fds[2], "rm: cannot remove '", *p,
                                           errno);
                    st = 1;
                }
            break;
        case utils::ShellCommandMkdir:
            st = 0;
            for (char **p = c->argv; *p; p++)
                if (!utils::directories_create(dir, *p)) {
                    utils::rm_error_report(
                        fds[2], "mkdir: cannot create directory '", *p,
                        errno == EEXIST ? ENOTDIR : errno);
                    st = 1;
                }
            break;
        case utils::ShellCommandFixdep:
            st = ops->fixdep(ops->ctx, c->argv[0], c->argv[1], c->argv[2],
                             c->redir, fds[2]);
            break;
        case utils::ShellCommandTool:
            st = ops->run_tool(ops->ctx, c->argv, c->assign, fds);
            if (c->xargs && st) {
                if (st == 255) {
                    st = 124;
                } else if (st >= 128) {
                    st = 125;
                } else if (st == 127) {
                    st = 127;
                } else if (st == 126) {
                    st = 126;
                } else {
                    st = 123;
                }
            }
            break;
        }
        if (st && errexit)
            break;
    }
    if (dir >= 0)
        port::fd_close(dir);
    return st;
}

int shell_run(const char *cwd, const char *script, bool errexit,
              const int fds[3], const struct utils::Callbacks *ops)
{
    utils::TokenList v = {.tokens = nullptr};
    utils::Script sc = {.commands = nullptr};
    int st = SHELL_DECLINE, i;

    if (utils::tokenize(script, &v) && utils::script_parse(&v, &sc, ops))
        st = utils::script_run(cwd, &sc, errexit, fds, ops);
    for (i = 0; i < sc.count; i++) {
        free(sc.commands[i].argv);
        free(sc.commands[i].assign);
        free(sc.commands[i].text);
    }
    free(sc.commands);
    for (i = 0; i < v.count; i++)
        free(v.tokens[i].text);
    free(v.tokens);
    return st;
}

} // namespace utils
