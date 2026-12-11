// The prefix server: `vbuild --prefix-server JOBS -j N ARGS` is vbuild again,
// a process of one thread (forking a threaded one is unsafe) that compiles
// ARGS, one compile with -fcxx-prefix=, up to the stop after the prefix
// (driver::Environment::cxx_boundary) and forks a child per line of JOBS,
// N at a time; each child goes on with its own files.  A line is main file
// and object, separated by \x1f, and for a build runner also the depfile (may
// be empty) and the depfile's target: such a child's output goes to
// OBJECT.vbuild-log, and the server prints "done INDEX STATUS" for it.  A
// two-field child keeps the compile's depfile and output (bench/).
// (doc/PLAN-cxx-snapshot.md CS4.)
#include "port/fd.h"
#include "vbuild.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include <sys/mman.h>
#include <sys/wait.h>

#include "driver/driver.h"
#include "frontend/cplusplus/owned.h"

// A child frees nothing: freeing the heap at its end writes into every
// chunk's header, which copies the server's pages, and its memory goes with
// it when it exits.  Not under a sanitizer, whose own free must see every
// block.
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) &&                    \
    !defined(__SANITIZE_THREAD__)
static bool child_frees_nothing = false;
extern "C" void vbuild_libc_free(void *pointer) __asm__("__libc_free");
extern "C" void free(void *pointer)
{
    if (!child_frees_nothing)
        vbuild_libc_free(pointer);
}
static void keep_memory()
{
    child_frees_nothing = true;
    cplusplus::process_ends_after_job = true;
}
#else
static void keep_memory()
{
}
#endif

namespace vbuild
{

namespace
{

struct Job {
    std::string main, object, depfile, target;
    bool reported = false; // a build runner's: logged and reported
    pid_t pid = -1;
};

struct Server {
    std::vector<Job> jobs;
    size_t width = 1;
};

// The writable anonymous memory collapsed into huge pages before the forks,
// so that a fork copies and an exit tears down fewer page table entries;
// only speed depends on it.
void collapse_memory()
{
#ifdef __linux__
    std::ifstream maps("/proc/self/maps");
    const uintptr_t huge = uintptr_t(2) << 20;
    std::string line;
    while (std::getline(maps, line)) {
        unsigned long a = 0, e = 0;
        char perms[8] = "", name[256] = "";
        if (std::sscanf(line.c_str(), "%lx-%lx %7s %*s %*s %*s %255s", &a, &e,
                        perms, name) < 3)
            continue;
        if (perms[1] != 'w' || perms[3] != 'p' ||
            (name[0] && std::strcmp(name, "[heap]") != 0))
            continue;
        uintptr_t from = (a + huge - 1) & ~(huge - 1), to = e & ~(huge - 1);
        if (to <= from)
            continue;
        void *at = reinterpret_cast<void *>(from);
        (void)madvise(at, to - from, MADV_HUGEPAGE);
#ifdef MADV_COLLAPSE
        (void)madvise(at, to - from, MADV_COLLAPSE);
#endif
    }
#endif
}

void log_to(const std::string &object)
{
    std::string path = object + ".vbuild-log";
    int fd = port::fd_open(
        path.c_str(), port::OPEN_WRITE | port::OPEN_CREATE | port::OPEN_TRUNC,
        0666);
    if (fd < 0)
        return;
    port::fd_dup_to(fd, 1);
    port::fd_dup_to(fd, 2);
    port::fd_close(fd);
}

// The compiler's stop after the prefix: returns in each child, with its
// files; the server exits here.
void at_boundary(void *context, driver::Files *files)
{
    Server &s = *static_cast<Server *>(context);
    size_t next = 0, running = 0;
    bool failed = false;

    collapse_memory();
    while (next < s.jobs.size() || running) {
        if (next < s.jobs.size() && running < s.width) {
            pid_t child = fork();
            if (child < 0) {
                std::perror("vbuild: fork");
                _exit(2);
            }
            if (!child) {
                const Job &j = s.jobs[next];
                keep_memory();
                files->main_file = j.main.c_str();
                files->output_file = j.object.c_str();
                if (j.reported) {
                    log_to(j.object);
                    files->depfile = nullptr;
                    if (!j.depfile.empty()) {
                        files->depfile = j.depfile.c_str();
                        files->depfile_target = j.target.c_str();
                    }
                }
                return;
            }
            s.jobs[next++].pid = child;
            running++;
            continue;
        }
        int status = 0;
        pid_t done = wait(&status);
        if (done < 0)
            _exit(2);
        running--;
        bool bad = !WIFEXITED(status) || WEXITSTATUS(status);
        failed = failed || bad;
        for (size_t k = 0; k < next; k++)
            if (s.jobs[k].pid == done && s.jobs[k].reported)
                dprintf(1, "done %zu %d\n", k, int(bad));
    }
    _exit(int(failed));
}

} // namespace

// argv: vbuild --compile COMPILER ARGS
int compile_driver(int argc, char **argv)
{
    driver::Environment env{};
    env.outfd = 1;
    env.errfd = 2;
    std::vector<std::string> args;
    if (!expand_response_files(std::vector<std::string>(argv + 2, argv + argc),
                               &args)) {
        std::fprintf(stderr, "vbuild: error: a response file is missing\n");
        return 1;
    }
    std::vector<char *> a;
    for (std::string &s : args)
        a.push_back(s.data());
    a.push_back(nullptr);
    return driver::job_run(int(args.size()), a.data(), &env);
}

int prefix_server(int argc, char **argv)
{
    // argv: vbuild --prefix-server JOBS -j N compiler ARGS
    if (argc < 7 || std::strcmp(argv[3], "-j") != 0) {
        std::fprintf(stderr, "vbuild: bad --prefix-server command\n");
        return 2;
    }
    Server s;
    s.width = size_t(std::max(1, std::atoi(argv[4])));
    std::ifstream list(argv[2], std::ios::binary);
    std::string line;
    while (std::getline(list, line)) {
        std::vector<std::string> field(1);
        for (char c : line) {
            if (c == '\x1f')
                field.emplace_back();
            else
                field.back() += c;
        }
        if (field.size() == 4)
            s.jobs.push_back(
                {field[0], field[1], field[2], field[3], true, -1});
        else if (field.size() == 2)
            s.jobs.push_back({field[0], field[1], "", "", false, -1});
    }
    driver::Environment env{};
    env.outfd = 1;
    env.errfd = 2;
    env.cxx_boundary = at_boundary;
    env.cxx_boundary_context = &s;
    // the server's own return is the boundary's _exit; here, a child's
    return driver::job_run(argc - 5, argv + 5, &env);
}

} // namespace vbuild
