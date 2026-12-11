/*
 * recipe.c: the callbacks utils/shell.cpp needs to run make's recipes inside the server (the `vsh`
 * shim, argv[0] sh).
 *
 * rsh interprets the subset of sh that kbuild recipes use; every tool call in a recipe that names one
 * of our shims (vcc, vas, vld, var, vcc-nm, vcc-objcopy in vccd_tool_directory) is turned into a request
 * (vccd_recipe_tool_run builds the raw bytes in per-thread buffers, with the recipe's NAME=VALUE assignments
 * first in the environment) and run through vccd_request_handle() in this thread, with the recipe's fds.  Anything
 * rsh does not know makes vccd_recipe_run return SHELL_DECLINE and the shim runs the real shell.  A tool call
 * too large for VCCD_PROTOCOL_PAYLOAD_MAX fails the recipe with 127.
 */
#include <array>
#include "port/fd.h"
#include "vccd-internal.h"

namespace vccd
{

/* a shim of ours: vcc, vas, vld or var next to vccd */
static bool recipe_is_tool(void *ctx, const char *argv0)
{
    const char *b = strrchr(argv0, '/');
    std::array<char, 4096> dir;
    std::array<char, 4096> real;
    size_t n;

    (void)ctx;
    if (!b || !*vccd::tool_directory ||
        (strcmp(b + 1, "vcc") && strcmp(b + 1, "vas") && strcmp(b + 1, "vld") &&
         strcmp(b + 1, "var") && strcmp(b + 1, "vcc-nm") &&
         strcmp(b + 1, "vcc-objcopy")))
        return false;
    n = static_cast<size_t>(b - argv0);
    if (n == strlen(vccd::tool_directory) &&
        !memcmp(argv0, vccd::tool_directory, n))
        return true;
    if (n >= sizeof(dir))
        return false;
    memcpy(dir.data(), argv0, n);
    dir[n] = 0;
    return port::path_real(dir.data(), real.data()) &&
           !strcmp(real.data(), vccd::tool_directory);
}

struct RecipeContext {
    const struct vccd::Request *request; /* the vsh request: cwd and env */
};

/* per thread: the request a recipe's tool call is turned into */
static thread_local char *recipe_request_buffer;
static thread_local char **recipe_request_strings;

static int recipe_tool_run(void *ctx, char **argv, char **assign,
                           const int fds[3])
{
    const struct vccd::Request *r =
        (static_cast<vccd::RecipeContext *>(ctx))->request;
    VccdRequestHeader *h;
    vccd::Request q;
    const char *kind = "bad";
    double t0 = vccd::clock_milliseconds();
    char *p, *end;
    int st, argc = 0, envc = 0;

    if (!vccd::recipe_request_buffer) {
        vccd::recipe_request_buffer = static_cast<char *>(
            mmap(nullptr, sizeof(VccdRequestHeader) + VCCD_PROTOCOL_PAYLOAD_MAX,
                 PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
        vccd::recipe_request_strings = static_cast<char **>(
            mmap(nullptr, VCCD_STRINGS_MAX * sizeof(char *),
                 PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
        if (vccd::recipe_request_buffer == MAP_FAILED ||
            vccd::recipe_request_strings == MAP_FAILED) {
            vccd::recipe_request_buffer = nullptr;
            vccd::request_message_write(r, "%s: error: %s\n", "out of memory");
            return 127;
        }
    }
    h = reinterpret_cast<VccdRequestHeader *>(vccd::recipe_request_buffer);
    p = vccd::recipe_request_buffer + sizeof(*h);
    end = p + VCCD_PROTOCOL_PAYLOAD_MAX;
#define PUT(s)                                                                 \
    do {                                                                       \
        size_t n_ = strlen(s) + 1;                                             \
        if (p + n_ > end)                                                      \
            goto big;                                                          \
        memcpy(p, s, n_);                                                      \
        p += n_;                                                               \
    } while (0)
    PUT(r->cwd);
    for (; argv[argc]; argc++)
        PUT(argv[argc]);
    /* the recipe's NAME=VALUE first, then the shell's environment without those names */
    for (char **a = assign; *a; a++, envc++)
        PUT(*a);
    for (char **e = r->envp; *e; e++) {
        bool dup = false;

        for (char **a = assign; *a && !dup; a++) {
            auto n = static_cast<size_t>(strchr(*a, '=') - *a + 1);

            dup = !strncmp(*e, *a, n);
        }
        if (!dup) {
            PUT(*e);
            envc++;
        }
    }
#undef PUT
    h->magic = VCCD_PROTOCOL_MAGIC;
    h->argc = static_cast<uint32_t>(argc);
    h->envc = static_cast<uint32_t>(envc);
    h->payload_len =
        static_cast<uint32_t>(p - (vccd::recipe_request_buffer + sizeof(*h)));
    if (!vccd::request_split(vccd::recipe_request_buffer,
                             vccd::recipe_request_strings, &q)) {
        vccd::request_message_write(r, "%s: error: %s\n",
                                    "bad tool call in recipe");
        return 127;
    }
    memcpy(q.fds, fds, sizeof(q.fds));
    st = vccd::request_handle(&q, &kind);
    vccd::request_log(&q, kind, st, t0);
    return st;
big:
    vccd::request_message_write(r, "%s: error: %s\n",
                                "recipe tool call too large");
    return 127;
}

static int recipe_fixdep_run(void *ctx, const char *dep, const char *target,
                             const char *cmd, const char *cmdfile, int errfd)
{
    return utils::fixdep_run(
        (static_cast<vccd::RecipeContext *>(ctx))->request->cwd, dep, target,
        cmd, cmdfile, errfd);
}

/* argv: sh -c SCRIPT or sh -ec SCRIPT (make's .SHELLFLAGS); anything else is the shell's */
VPRIV int recipe_run(const struct vccd::Request *r)
{
    vccd::RecipeContext ctx = {r};
    utils::Callbacks ops = {.ctx = &ctx,
                            .is_tool = vccd::recipe_is_tool,
                            .run_tool = vccd::recipe_tool_run,
                            .fixdep = vccd::recipe_fixdep_run};

    if (r->argc != 3 || (strcmp(r->argv[1], "-c") && strcmp(r->argv[1], "-ec")))
        return SHELL_DECLINE;
    return utils::shell_run(r->cwd, r->argv[2], r->argv[1][1] == 'e', r->fds,
                            &ops);
}

} // namespace vccd
