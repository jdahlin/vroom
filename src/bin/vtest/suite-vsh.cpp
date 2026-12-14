/*
 * The vsh suite: vsh (kbuild's recipe shell, vccd's rsh) against what /bin/dash did on the same scripts, checked
 * in once (src/test/vsh/cases.tsv: the scripts, cases.expect: status, standard output, standard error where the
 * case compares it, and the files left in the tree).  Each script runs in a fresh copy of a small tree.  A script
 * rsh must run itself gets VSH_REAL=/bin/false, so a fallback shows as a mismatch; one it must decline gets a real
 * shell and is counted in vccd's log (`vccd sh-decl`).  Objects and archives are compared as present, not bytes.
 * Not here: the two cases that need kbuild's fixdep from a built kernel tree.
 */
#include "check.h"
#include <array>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct VshCase {
    char *name = nullptr;
    bool own = false, compare_error = false;
    char *script = nullptr;
    char *expected =
        nullptr; /* the block of cases.expect after its `== NAME` line */
};

struct VshContext {
    char *root = nullptr, *build = nullptr, *socket_path = nullptr;
    char *shell = nullptr;
    Array<VshCase> table;
    CheckCases cases = {};
};

VshContext vsh_context;

struct Bytes {
    char *v = nullptr;
    size_t n = 0, cap = 0;
    void add(const char *p, size_t k)
    {
        if (n + k + 1 > cap) {
            cap = (n + k + 1) * 2;
            v = static_cast<char *>(realloc(v, cap));
        }
        memcpy(v + n, p, k);
        n += k;
        v[n] = 0;
    }
    void add(const char *s)
    {
        add(s, strlen(s));
    }
};

/* the escaped form of a byte string in cases.expect; @BIN@ for the tools' directory */
void escape(Bytes *out, const char *data, size_t length, const char *build,
            const char *shell)
{
    size_t shell_length = strlen(shell);
    size_t build_length = strlen(build);
    for (size_t i = 0; i < length; i++) {
        if (i + build_length <= length &&
            !memcmp(data + i, build, build_length)) {
            out->add("@BIN@");
            i += build_length - 1;
            continue;
        }
        if (i + shell_length <= length &&
            !memcmp(data + i, shell, shell_length)) {
            out->add("@SH@");
            i += shell_length - 1;
            continue;
        }
        auto c = static_cast<unsigned char>(data[i]);
        if (c == '\\') {
            out->add("\\\\");
        } else if (c == '\n') {
            out->add("\\n");
        } else if (c == '\t') {
            out->add("\\t");
        } else if (c >= 32 && c < 127) {
            char ch = static_cast<char>(c);
            out->add(&ch, 1);
        } else {
            std::array<char, 8> hex = {};
            snprintf(hex.data(), hex.size(), "\\x%02x", c);
            out->add(hex.data());
        }
    }
}

char *replace_all(const char *text, const char *from, const char *to)
{
    Bytes out;
    size_t k = strlen(from);
    for (const char *p = text; *p;) {
        if (!strncmp(p, from, k)) {
            out.add(to);
            p += k;
        } else {
            out.add(p, 1);
            p++;
        }
    }
    if (!out.v)
        out.add("");
    return out.v;
}

void tree_collect(const char *root, const char *relative, Array<char *> *paths)
{
    char *dir = text_dup(root);
    if (relative[0])
        dir = text_format("%s/%s", root, relative);
    DIR *d = opendir(dir);
    if (!d)
        return;
    while (dirent *e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char *child = text_dup(e->d_name);
        if (relative[0])
            child = text_format("%s/%s", relative, e->d_name);
        char *full = text_format("%s/%s", root, child);
        struct stat st = {};
        stat(full, &st);
        if (S_ISDIR(st.st_mode)) {
            paths->add() = text_format("%s/", child);
            tree_collect(root, child, paths);
        } else {
            paths->add() = child;
        }
        free(full);
    }
    closedir(d);
}

int path_compare(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

void file_put(const char *dir, const char *name, const char *text)
{
    char *path = text_format("%s/%s", dir, name);
    char *slash = strrchr(path, '/');
    *slash = 0;
    char *make = text_format("mkdir -p '%s'", path);
    if (system(make))
        perror("mkdir");
    free(make);
    *slash = '/';
    FILE *f = fopen(path, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

char *judge_vsh(void *context, int index)
{
    auto *ctx = static_cast<VshContext *>(context);
    VshCase *c = nullptr;
    for (int i = 0; i < ctx->table.n; i++)
        if (!strcmp(ctx->table[i].name, ctx->cases.names[index]))
            c = &ctx->table[i];
    std::array<char, PATH_MAX> directory = {};
    snprintf(directory.data(), directory.size(), "%s/build/vtest-vsh-XXXXXX",
             ctx->root);
    if (!mkdtemp(directory.data())) {
        char *build = text_format("%s/build", ctx->root);
        mkdir(build, 0777);
        free(build);
        if (!mkdtemp(directory.data()))
            return text_dup("cannot make a temporary directory");
    }
    const char *dir = directory.data();
    file_put(dir, "x.c", "int x(void) { return 1; }\n");
    file_put(dir, "y.c", "int y;\n");
    file_put(dir, "bad.c", "int bad( {\n");
    file_put(dir, "sub/keep", "k\n");
    file_put(dir, ".w.d", "w: x.c sub/keep\n");
    char *script = replace_all(c->script, "@BIN@", ctx->build);
    char *out_path = text_format("%s.out", dir);
    char *err_path = text_format("%s.err", dir);
    pid_t pid = fork();
    if (pid == 0) {
        if (chdir(dir))
            _exit(126);
        int out = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int err = open(err_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        int null = open("/dev/null", O_RDONLY);
        dup2(null, 0);
        dup2(out, 1);
        dup2(err, 2);
        setenv("VCC_SOCK", ctx->socket_path, 1);
        if (c->own)
            setenv("VSH_REAL", "/bin/false", 1);
        else
            setenv("VSH_REAL", ctx->shell, 1);
        char *vsh = text_format("%s/vsh/sh", ctx->build);
        execl(vsh, vsh, "-c", script, static_cast<char *>(nullptr));
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    int rc = 128 + WTERMSIG(status);
    if (WIFEXITED(status))
        rc = WEXITSTATUS(status);
    size_t length = 0;
    char *out = file_text(out_path, &length);
    size_t out_length = length;
    char *err = file_text(err_path, &length);
    size_t err_length = length;
    Bytes actual;
    char *rc_line = text_format("rc %d\nout ", rc);
    actual.add(rc_line);
    escape(&actual, out, out_length, ctx->build, ctx->shell);
    actual.add("\n");
    if (c->compare_error) {
        actual.add("err ");
        escape(&actual, err, err_length, ctx->build, ctx->shell);
        actual.add("\n");
    }
    Array<char *> paths;
    tree_collect(dir, "", &paths);
    qsort(paths.v, static_cast<size_t>(paths.n), sizeof(char *), path_compare);
    for (int i = 0; i < paths.n; i++) {
        actual.add("file ");
        escape(&actual, paths[i], strlen(paths[i]), ctx->build, ctx->shell);
        actual.add(" ");
        size_t k = strlen(paths[i]);
        if (paths[i][k - 1] == '/') {
            actual.add("<dir>");
        } else if (k > 2 && (!strcmp(paths[i] + k - 2, ".o") ||
                             !strcmp(paths[i] + k - 2, ".a"))) {
            actual.add("<object>");
        } else {
            char *full = text_format("%s/%s", dir, paths[i]);
            size_t body_length = 0;
            char *body = file_text(full, &body_length);
            if (body)
                escape(&actual, body, body_length, ctx->build, ctx->shell);
            free(full);
        }
        actual.add("\n");
    }
    char *problem = nullptr;
    if (strcmp(actual.v, c->expected))
        problem =
            text_format("differs from dash's:\n--- expected\n%s--- actual\n%s",
                        c->expected, actual.v);
    char *clean = text_format("rm -rf '%s' '%s' '%s'", dir, out_path, err_path);
    if (system(clean))
        fprintf(stderr, "cannot remove %s\n", dir);
    return problem;
}

void table_read(VshContext *ctx)
{
    char *dir = text_format("%s/src/test/vsh", ctx->root);
    char *cases_path = text_format("%s/cases.tsv", dir);
    char *expect_path = text_format("%s/cases.expect", dir);
    size_t length = 0;
    char *cases = file_text(cases_path, &length);
    char *expect = file_text(expect_path, &length);
    if (!cases || !expect)
        return;
    char *rest = cases;
    for (char *line = nullptr; (line = strsep(&rest, "\n"));) {
        if (!*line || *line == '#')
            continue;
        VshCase &c = ctx->table.add();
        c.name = text_dup(strsep(&line, "\t"));
        c.own = line[0] == '1';
        strsep(&line, "\t");
        c.compare_error = line[0] == '1';
        strsep(&line, "\t");
        c.script = text_dup(line);
    }
    /* the blocks of the expectation, by name */
    char *block = expect;
    while (block && !strncmp(block, "== ", 3)) {
        char *name = block + 3;
        char *eol = strchr(name, '\n');
        *eol = 0;
        char *body = eol + 1;
        char *next = strstr(body, "\n== ");
        char *text = nullptr;
        if (next) {
            text = text_format("%.*s", static_cast<int>(next + 1 - body), body);
            next++;
        } else {
            text = text_dup(body);
        }
        for (int i = 0; i < ctx->table.n; i++)
            if (!strcmp(ctx->table[i].name, name))
                ctx->table[i].expected = text;
        block = next;
    }
}

int run_vsh(const Host &h, const Options &o)
{
    vsh_context.cases.suite = "vsh";
    vsh_context.root = text_dup(h.source_root);
    std::array<char, PATH_MAX> self = {};
    ssize_t length = readlink("/proc/self/exe", self.data(), self.size() - 1);
    if (length > 0) {
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
    }
    vsh_context.build = text_dup(self.data());
    vsh_context.shell = text_dup("/bin/sh");
    if (file_exists("/bin/dash"))
        vsh_context.shell = text_dup("/bin/dash");
    table_read(&vsh_context);
    for (int i = 0; i < vsh_context.table.n; i++)
        vsh_context.cases.names.add() = text_dup(vsh_context.table[i].name);
    char *work = text_format("%s/build/vtest-vsh-server", h.source_root);
    char *make = text_format("rm -rf '%s'; mkdir -p '%s'", work, work);
    if (system(make))
        perror("mkdir");
    vsh_context.socket_path = text_format("%s/vccd.sock", work);
    char *log_path = text_format("%s/vccd.log", work);
    pid_t server = fork();
    if (server == 0) {
        int log = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        dup2(log, 2);
        setenv("VCC_LOG", "1", 1);
        char *vccd = text_format("%s/vccd", vsh_context.build);
        execl(vccd, vccd, "--sock", vsh_context.socket_path, "-j", "2",
              static_cast<char *>(nullptr));
        _exit(127);
    }
    for (int i = 0; i < 500 && access(vsh_context.socket_path, F_OK); i++)
        usleep(20000);
    vsh_context.cases.judge = judge_vsh;
    vsh_context.cases.context = &vsh_context;
    vsh_context.cases.forked = true;
    int status = check_run(&vsh_context.cases, o);
    kill(server, SIGTERM);
    int st = 0;
    waitpid(server, &st, 0);
    if (!o.list && o.filters.n == 0) {
        size_t log_length = 0;
        char *log = file_text(log_path, &log_length);
        int declined = 0, want = 0;
        for (const char *at = log; at && (at = strstr(at, "vccd sh-decl"));
             at++)
            declined++;
        for (int i = 0; i < vsh_context.table.n; i++)
            if (!vsh_context.table[i].own)
                want++;
        if (declined != want) {
            fprintf(stderr, "vsh: vccd declined %d recipes, expected %d\n",
                    declined, want);
            status = 1;
        }
    }
    char *clean = text_format("rm -rf '%s'", work);
    if (system(clean))
        perror("rm");
    return status;
}

Suite vsh_suite = {
    .name = "vsh",
    .about = "vsh/rsh against dash's recorded answers on kbuild-style recipes",
    .run = run_vsh};
SuiteRegistration vsh_registration(&vsh_suite);

} // namespace

} // namespace vtest_suite
