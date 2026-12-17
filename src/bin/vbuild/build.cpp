// vbuild: the build log, edge classification and the executor.  Every edge
// runs as `/bin/sh -c COMMAND`, but the compiles of a prefix group
// (prefix.cpp).
//
// Dirtiness is decided when an edge is ready (all its inputs built), from
// the files as they are then: an output missing, an input newer than the
// oldest output, or a command that differs from the log's.  An input whose
// edge left its output untouched (restat) therefore does not make anything
// downstream dirty.
//
// The ready edges start in order of their critical path: the longest chain
// of expected durations (the log's, else 1) from the edge to a target.
#include "port/clock.h"
#include "port/fd.h"
#include "vbuild.h"

#include "port/task.h"
#include "scan.h"

#include <algorithm>
#include <cerrno>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <queue>
#include <sstream>
#include <thread>

#include <spawn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>

extern char **environ;

namespace vbuild
{

const char *edge_kind_name(EdgeKind k)
{
    switch (k) {
    case EdgeKind::Phony:
        return "phony";
    case EdgeKind::Compile:
        return "compile";
    case EdgeKind::Link:
        return "link";
    case EdgeKind::Archive:
        return "archive";
    case EdgeKind::Tool:
        return "tool";
    case EdgeKind::Shell:
        return "shell";
    }
    return "?";
}

uint64_t hash_command(const std::string &s)
{
    // FNV-1a, 64 bits: only compared with itself
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

static int64_t now_ms()
{
    return static_cast<int64_t>(port::clock_seconds() * 1000);
}

static int64_t stat_mtime(const std::string &path)
{
    port::FileStat st;
    if (port::path_stat(path.c_str(), &st) != 0)
        return 0;
    int64_t t = int64_t(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec;
    if (t == 0)
        t = 1;
    return t;
}

// mkdir -p of the directory holding path
static void make_parent_dirs(const std::string &path)
{
    size_t slash = path.rfind('/');
    if (slash == std::string::npos || slash == 0)
        return;
    std::string dir = path.substr(0, slash);
    port::FileStat st;
    if (port::path_stat(dir.c_str(), &st) == 0)
        return;
    make_parent_dirs(dir);
    port::path_make_directory(dir.c_str(), 0777);
}

// ---- classification -------------------------------------------------------

// The commands of a list joined by && (sh's word splitting: quotes and
// backslashes, no expansions); *simple is false for anything else (pipes,
// redirections, expansions, other operators).
std::vector<std::vector<std::string>> split_commands(const std::string &cmd,
                                                     bool *simple)
{
    std::vector<std::vector<std::string>> out(1);
    std::string cur;
    bool have = false;
    *simple = true;
    auto end_word = [&]() {
        if (have)
            out.back().push_back(cur);
        cur.clear();
        have = false;
    };
    for (size_t i = 0; i < cmd.size(); i++) {
        char c = cmd[i];
        if (c == ' ' || c == '\t' || c == '\n') {
            end_word();
            continue;
        }
        if (c == '&' && i + 1 < cmd.size() && cmd[i + 1] == '&') {
            end_word();
            out.emplace_back();
            i++;
            continue;
        }
        if (std::strchr("&|;<>`()*?[~", c) || c == '$') {
            *simple = false;
            return out;
        }
        if (c == '\\') {
            if (i + 1 >= cmd.size()) {
                *simple = false;
                return out;
            }
            cur += cmd[++i];
            have = true;
            continue;
        }
        if (c == '\'') {
            size_t j = cmd.find('\'', i + 1);
            if (j == std::string::npos) {
                *simple = false;
                return out;
            }
            cur += cmd.substr(i + 1, j - i - 1);
            have = true;
            i = j;
            continue;
        }
        if (c == '"') {
            size_t j = i + 1;
            for (; j < cmd.size() && cmd[j] != '"'; j++) {
                if (cmd[j] == '$' || cmd[j] == '`') {
                    *simple = false;
                    return out;
                }
                if (cmd[j] == '\\' && j + 1 < cmd.size() &&
                    std::strchr("\"\\$`", cmd[j + 1])) {
                    cur += cmd[++j];
                    continue;
                }
                cur += cmd[j];
            }
            if (j >= cmd.size()) {
                *simple = false;
                return out;
            }
            have = true;
            i = j;
            continue;
        }
        cur += c;
        have = true;
    }
    end_word();
    return out;
}

static std::string tool_name(const std::string &argv0)
{
    std::string b = argv0;
    size_t slash = b.rfind('/');
    if (slash != std::string::npos)
        b = b.substr(slash + 1);
    // clang++-23, gcc-14, x86_64-linux-gnu-g++, ...
    size_t dash = b.rfind('-');
    if (dash != std::string::npos && dash + 1 < b.size() &&
        std::all_of(b.begin() + dash + 1, b.end(),
                    [](char c) { return (c >= '0' && c <= '9') || c == '.'; }))
        b = b.substr(0, dash);
    return b;
}

static bool is_driver(const std::string &t)
{
    static constexpr const char *names[] = {"clang", "clang++", "gcc", "g++",
                                            "cc",    "c++",     "v++", "vcc"};
    for (const char *n : names) {
        if (t == n)
            return true;
        size_t len = std::strlen(n);
        if (t.size() > len && t.compare(t.size() - len, len, n) == 0 &&
            t[t.size() - len - 1] == '-')
            return true;
    }
    return false;
}

// whether a driver's arguments ask for something other than a link
static bool compile_mode(const std::vector<std::string> &w, size_t from)
{
    for (size_t i = from; i < w.size(); i++) {
        if (w[i] == "-c" || w[i] == "-S" || w[i] == "-E" ||
            w[i] == "-fsyntax-only" || w[i] == "-M" || w[i] == "-MM")
            return true;
    }
    return false;
}

static EdgeKind classify_words(const std::vector<std::string> &w)
{
    size_t first = 0;
    // wrappers: ccache, env VAR=...
    while (first < w.size()) {
        std::string t = tool_name(w[first]);
        if (t == "ccache" || t == "sccache" || t == "env" ||
            w[first].find('=') != std::string::npos) {
            first++;
            continue;
        }
        break;
    }
    if (first >= w.size())
        return EdgeKind::Shell;
    std::string t = tool_name(w[first]);
    if (is_driver(t)) {
        if (compile_mode(w, first + 1))
            return EdgeKind::Compile;
        return EdgeKind::Link;
    }
    if (t == "ld" || t == "ld.lld" || t == "lld" || t == "vlink" ||
        t == "vld" || t == "mold" || t == "ld.gold")
        return EdgeKind::Link;
    if (t == "ar" || t == "llvm-ar" || t == "var")
        return EdgeKind::Archive;
    if ((t == "python3" || t == "python") && first + 1 < w.size()) {
        // GN's toolchain wrappers: the real command follows "--"
        std::string script = tool_name(w[first + 1]);
        if (script.find("link_wrapper") != std::string::npos ||
            script.find("solink_wrapper") != std::string::npos) {
            for (size_t i = first + 2; i < w.size(); i++) {
                if (w[i] == "--")
                    return classify_words(
                        std::vector<std::string>(w.begin() + i + 1, w.end()));
            }
        }
    }
    static constexpr const char *tools[] = {
        "nm",         "llvm-nm", "objcopy",     "llvm-objcopy", "strip",
        "llvm-strip", "ranlib",  "llvm-ranlib", "cp",           "touch",
        "mkdir",      "rm",      "ln",          "true",         "python3",
        "python",     "cmake"};
    for (const char *n : tools) {
        if (t == n)
            return EdgeKind::Tool;
    }
    return EdgeKind::Shell;
}

EdgeKind Edge::kind() const
{
    if (is_phony())
        return EdgeKind::Phony;
    bool simple = false;
    std::vector<std::vector<std::string>> cmds =
        split_commands(command(), &simple);
    if (!simple)
        return EdgeKind::Shell;
    // CMake's "cd DIR && CMD" and ": && CMD && :" are CMD in another directory
    std::vector<const std::vector<std::string> *> real;
    for (const auto &c : cmds) {
        if (c.empty() || (c.size() == 1 && c[0] == ":"))
            continue;
        if (c.size() == 2 && c[0] == "cd")
            continue;
        real.push_back(&c);
    }
    if (real.size() != 1)
        return EdgeKind::Shell;
    return classify_words(*real[0]);
}

// path with its "name/.." and "." removed, by name; empty where a name before
// ".." is no directory, so that cd would fail
static std::string logical_path(const std::string &path)
{
    std::vector<std::string> parts;
    for (size_t from = 0; from <= path.size();) {
        size_t to = std::min(path.find('/', from), path.size());
        std::string part = path.substr(from, to - from);
        from = to + 1;
        if (part.empty() || part == ".")
            continue;
        if (part == ".." && !parts.empty() && parts.back() != "..") {
            std::string left;
            if (!path.empty() && path[0] == '/')
                left = "/";
            for (const std::string &name : parts)
                left += name + "/";
            port::FileStat st;
            if (port::path_stat(left.c_str(), &st) != 0 ||
                !port::mode_is_directory(st.st_mode))
                return std::string();
            parts.pop_back();
        } else
            parts.push_back(part);
    }
    std::string out;
    if (!path.empty() && path[0] == '/')
        out = "/";
    for (size_t i = 0; i < parts.size(); i++) {
        if (i)
            out += '/';
        out += parts[i];
    }
    if (out.empty())
        out = ".";
    return out;
}

// The argv and directory of a compile or link edge that runs a compiler
// driver: its one real command, after CMake's `cd DIR &&` and `:`.  False when
// it is not one.
static bool driver_argv(const Edge *e, std::vector<std::string> *argv,
                        std::string *cwd)
{
    bool simple = false;
    std::vector<std::vector<std::string>> cmds =
        split_commands(e->command(), &simple);
    if (!simple)
        return false;
    const std::vector<std::string> *real = nullptr;
    cwd->clear();
    for (const auto &c : cmds) {
        if (c.empty() || (c.size() == 1 && c[0] == ":"))
            continue;
        if (c.size() == 2 && c[0] == "cd") {
            if (real)
                return false;
            // composed as the shell's logical cd does; where one would
            // fail, the command is left to the shell, which stops there
            if (cwd->empty() || c[1].rfind('/', 0) == 0)
                *cwd = logical_path(c[1]);
            else
                *cwd = logical_path(*cwd + "/" + c[1]);
            port::FileStat st;
            if (port::path_stat(cwd->c_str(), &st) != 0 ||
                !port::mode_is_directory(st.st_mode))
                return false;
            continue;
        }
        if (real)
            return false;
        real = &c;
    }
    if (!real || real->empty())
        return false;
    size_t first = 0;
    while (first < real->size() && (tool_name((*real)[first]) == "ccache" ||
                                    tool_name((*real)[first]) == "sccache"))
        first++;
    if (first >= real->size() || !is_driver(tool_name((*real)[first])))
        return false;
    argv->assign(real->begin() + first, real->end());
    return true;
}

// clang++ compiles a .c file as C++; the driver ignores argv[0]
static void language_of_driver(std::vector<std::string> *argv,
                               const std::string &cwd)
{
    std::string t = tool_name((*argv)[0]);
    // v++ picks the language of a .c file as clang does, not as clang++ does
    if (t == "v++" || t.size() <= 2 || t.compare(t.size() - 2, 2, "++") != 0)
        return;
    std::vector<std::string> words;
    if (!expand_response_files(*argv, &words, cwd))
        words = *argv;
    // -x covers every input: assembly beside it must keep its own language
    bool has_x = false, has_assembly = false;
    for (const std::string &a : words) {
        has_x = has_x || a.rfind("-x", 0) == 0;
        has_assembly =
            has_assembly || (a.size() > 2 && a[0] != '-' &&
                             (a.compare(a.size() - 2, 2, ".s") == 0 ||
                              a.compare(a.size() - 2, 2, ".S") == 0));
    }
    if (!has_x && !has_assembly)
        argv->insert(argv->begin() + 1, {"-x", "c++"});
}

// The argv and directory of a compile edge.
static bool compile_argv(const Edge *e, std::vector<std::string> *argv,
                         std::string *cwd)
{
    if (e->kind() != EdgeKind::Compile || !driver_argv(e, argv, cwd))
        return false;
    language_of_driver(argv, *cwd);
    return true;
}

// ---- build log -------------------------------------------------------------

bool BuildLog::load(const std::string &dir, std::string *err)
{
    std::string d = dir + "/.vbuild";
    if (port::path_make_directory(d.c_str(), 0777) != 0 && errno != EEXIST) {
        *err = "mkdir " + d + ": " + std::strerror(errno);
        return false;
    }
    path = d + "/log";
    std::ifstream f(path);
    if (!f)
        return true;
    std::string line;
    if (!std::getline(f, line) || line != "# vbuild log 1")
        return true; // another version: start afresh
    while (std::getline(f, line)) {
        std::vector<std::string> fields;
        size_t i = 0;
        for (;;) {
            size_t j = line.find('\t', i);
            if (j == std::string::npos) {
                fields.push_back(line.substr(i));
                break;
            }
            fields.push_back(line.substr(i, j - i));
            i = j + 1;
        }
        if (fields.size() < 5)
            continue;
        LogEntry e;
        e.command_hash = std::strtoull(fields[1].c_str(), nullptr, 16);
        e.mtime = std::strtoll(fields[2].c_str(), nullptr, 10);
        e.duration_ms = std::strtoll(fields[3].c_str(), nullptr, 10);
        e.peak_rss_kb = std::strtoll(fields[4].c_str(), nullptr, 10);
        for (size_t k = 5; k < fields.size(); k++)
            e.deps.push_back(fields[k]);
        entries[fields[0]] = std::move(e);
    }
    return true;
}

bool BuildLog::save(std::string *err) const
{
    std::string tmp = path + ".tmp";
    FILE *f = std::fopen(tmp.c_str(), "w");
    if (!f) {
        *err = "writing " + tmp + ": " + std::strerror(errno);
        return false;
    }
    std::fputs("# vbuild log 1\n", f);
    for (const auto &kv : entries) {
        const LogEntry &e = kv.second;
        std::fprintf(f, "%s\t%llx\t%lld\t%lld\t%lld", kv.first.c_str(),
                     (unsigned long long)e.command_hash, (long long)e.mtime,
                     (long long)e.duration_ms, (long long)e.peak_rss_kb);
        for (const std::string &d : e.deps)
            std::fprintf(f, "\t%s", d.c_str());
        std::fputc('\n', f);
    }
    if (std::fclose(f) != 0 || std::rename(tmp.c_str(), path.c_str()) != 0) {
        *err = "writing " + path + ": " + std::strerror(errno);
        return false;
    }
    return true;
}

// ---- depfiles --------------------------------------------------------------

// The prerequisites of a Makefile-style depfile (gcc -MD): everything after
// the first ':' of each rule, with \-escaped spaces and line continuations.
bool read_depfile(const std::string &path, std::vector<std::string> *deps)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    std::stringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    std::string cur;
    bool in_deps = false;
    auto flush = [&]() {
        if (!cur.empty() && in_deps)
            deps->push_back(canonicalize_path(cur));
        cur.clear();
    };
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size()) {
            char d = s[i + 1];
            if (d == '\n') {
                flush();
                i++;
                continue;
            }
            if (d == '\r' && i + 2 < s.size() && s[i + 2] == '\n') {
                flush();
                i += 2;
                continue;
            }
            if (d == ' ' || d == '#' || d == '\\') {
                cur += d;
                i++;
                continue;
            }
        }
        if (c == '$' && i + 1 < s.size() && s[i + 1] == '$') {
            cur += '$';
            i++;
            continue;
        }
        if (c == ':' && !in_deps &&
            (i + 1 >= s.size() || s[i + 1] == ' ' || s[i + 1] == '\n' ||
             s[i + 1] == '\r')) {
            cur.clear();
            in_deps = true;
            continue;
        }
        if (c == '\n') {
            flush();
            in_deps = false;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            flush();
            continue;
        }
        cur += c;
    }
    flush();
    return true;
}

// ---- running commands ------------------------------------------------------

namespace
{

struct Finished {
    Edge *edge;
    int status;
    std::string output;
    int64_t duration_ms;
    int64_t peak_rss_kb;
    int64_t cpu_ms;
    bool prefixed = false;    // compiled with a shared prefix
    bool from_prefix = false; // started by start_prefixed
};

struct Runner {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Finished> finished;
    int running = 0;
    int prefixed_running = 0;
    int direct_running() const
    {
        return running - prefixed_running;
    }

    void push(Finished r)
    {
        std::lock_guard<std::mutex> lock(mu);
        finished.push_back(std::move(r));
        cv.notify_one();
    }

    // Edges' own commands, run as they are added, at most jobs at a time.
    struct OwnCommands {
        Runner *runner;
        std::mutex mu;
        std::condition_variable cv;
        std::deque<Edge *> edges;
        std::vector<std::thread> threads;
        size_t added = 0, idle = 0;
        int jobs;
        bool closed = false;

        OwnCommands(Runner *r, int j) : runner(r), jobs(j)
        {
        }

        void add(Edge *e)
        {
            std::lock_guard<std::mutex> lock(mu);
            edges.push_back(e);
            added++;
            if (!idle && int(threads.size()) < jobs)
                threads.emplace_back([this] { work(); });
            cv.notify_one();
        }

        void work()
        {
            std::unique_lock<std::mutex> lock(mu);
            for (;;) {
                idle++;
                cv.wait(lock, [this] { return closed || !edges.empty(); });
                idle--;
                if (edges.empty())
                    return;
                Edge *e = edges.front();
                edges.pop_front();
                lock.unlock();
                if (!e->outputs.empty())
                    name_thread("a", e->outputs[0]->path);
                Finished r = runner->run(e, e->command(), false);
                r.from_prefix = true;
                runner->push(std::move(r));
                lock.lock();
            }
        }

        size_t finish()
        {
            {
                std::lock_guard<std::mutex> lock(mu);
                closed = true;
            }
            cv.notify_all();
            for (std::thread &t : threads)
                t.join();
            return added;
        }
    };

    // The groups' compiles, one group at a time, each forked from its prefix
    // (-j wide); a compile the prefix cannot do runs its own command.
    void start_prefixed(std::vector<PrefixGroup> groups, int jobs,
                        Verified &verified)
    {
        for (const PrefixGroup &g : groups) {
            running += int(g.members.size());
            prefixed_running += int(g.members.size());
        }
        std::thread([this, jobs, &verified,
                     groups = std::move(groups)]() mutable {
            for (PrefixGroup &g : groups) {
                // a compile the prefix will not do runs its own command at
                // once, beside the batch
                struct Context {
                    Runner *runner;
                    PrefixGroup *group;
                    std::vector<bool> reported;
                    OwnCommands own;
                } c{this, &g, std::vector<bool>(g.members.size()),
                    OwnCommands(this, jobs)};
                run_prefix_group(
                    g, jobs, verified,
                    [](void *p, size_t i, bool ok, std::string output) {
                        Context &c = *static_cast<Context *>(p);
                        Edge *e = c.group->members[i].edge;
                        c.reported[i] = true;
                        if (ok)
                            c.runner->push(Finished{e, 0, std::move(output), 0,
                                                    0, 0, true});
                        else
                            c.own.add(e);
                    },
                    &c);
                for (size_t i = 0; i < g.members.size(); i++)
                    if (!c.reported[i])
                        c.own.add(g.members[i].edge);
                size_t again = c.own.finish();
                if (again)
                    std::fprintf(stderr,
                                 "vbuild: %zu of %zu compiled without the "
                                 "shared prefix\n",
                                 again, g.members.size());
            }
        }).detach();
    }

    void start(Edge *edge, const std::string &cmd, bool console)
    {
        running++;
        std::thread([this, edge, cmd, console]() {
            if (!edge->outputs.empty())
                name_thread("a", edge->outputs[0]->path);
            Finished r = run(edge, cmd, console);
            std::lock_guard<std::mutex> lock(mu);
            finished.push_back(std::move(r));
            cv.notify_one();
        }).detach();
    }

    static Finished run(Edge *edge, const std::string &cmd, bool console)
    {
        Finished r{edge, -1, std::string(), 0, 0, 0};
        JobSlot slot;
        int64_t t0 = now_ms();
        int fds[2] = {-1, -1};
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        if (!console) {
            if (pipe2(fds, port::OPEN_CLOEXEC) != 0) {
                r.output = std::string("pipe: ") + std::strerror(errno) + "\n";
                return r;
            }
            posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
            posix_spawn_file_actions_adddup2(&fa, fds[1], 2);
            posix_spawn_file_actions_addopen(&fa, 0, "/dev/null",
                                             port::OPEN_READ, 0);
        }
        // a compiler's command is vbuild's own compiler or linker: no other
        // compiler is ever run
        std::vector<std::string> words;
        std::string cwd, program = "/bin/sh";
        if (compile_argv(edge, &words, &cwd)) {
            words.insert(words.begin(), {"vbuild", "--compile"});
            program = "/proc/self/exe";
        } else if (edge->kind() == EdgeKind::Link &&
                   driver_argv(edge, &words, &cwd)) {
            // the mode may be in a response file, written by now
            std::vector<std::string> expanded;
            bool compiles = expand_response_files(words, &expanded, cwd) &&
                            compile_mode(expanded, 1);
            if (compiles)
                language_of_driver(&words, cwd);
            const char *mode = "--link";
            if (compiles)
                mode = "--compile";
            words.insert(words.begin(), {"vbuild", mode});
            program = "/proc/self/exe";
        } else {
            words = {"/bin/sh", "-c", cmd};
        }
        if (program != "/bin/sh" && !cwd.empty())
            posix_spawn_file_actions_addchdir_np(&fa, cwd.c_str());
        std::vector<char *> argv;
        for (std::string &w : words)
            argv.push_back(w.data());
        argv.push_back(nullptr);
        pid_t pid = 0;
        int e = posix_spawn(&pid, program.c_str(), &fa, nullptr, argv.data(),
                            environ);
        posix_spawn_file_actions_destroy(&fa);
        if (!console)
            port::file_close(fds[1]);
        if (e != 0) {
            r.output = std::string("posix_spawn: ") + std::strerror(e) + "\n";
            if (!console)
                port::file_close(fds[0]);
            return r;
        }
        if (!console) {
            char buf[65536];
            for (;;) {
                ptrdiff_t n = port::file_read_bytes(fds[0], buf, sizeof buf);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0)
                    break;
                r.output.append(buf, size_t(n));
            }
            port::file_close(fds[0]);
        }
        int status = 0;
        struct rusage ru;
        std::memset(&ru, 0, sizeof ru);
        while (wait4(pid, &status, 0, &ru) < 0 && errno == EINTR) {
        }
        if (WIFEXITED(status))
            r.status = WEXITSTATUS(status);
        else
            r.status = 128 + WTERMSIG(status);
        r.duration_ms = now_ms() - t0;
        r.peak_rss_kb = ru.ru_maxrss;
        r.cpu_ms = (int64_t(ru.ru_utime.tv_sec) + ru.ru_stime.tv_sec) * 1000 +
                   (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1000;
        return r;
    }

    Finished wait()
    {
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [this]() { return !finished.empty(); });
        Finished r = std::move(finished.front());
        finished.pop_front();
        running--;
        if (r.from_prefix)
            prefixed_running--;
        return r;
    }
};

struct Builder {
    State &state;
    BuildLog &log;
    const Options &opts;
    std::vector<Edge *> wanted;
    int total = 0;    // wanted edges with a command
    int finished = 0; // of those: ran or found clean
    int started = 0;
    int clean = 0; // wanted edges found up to date
    int failures = 0;
    bool ran_any = false;
    std::string err;
    FILE *report = nullptr;

    Builder(State &s, BuildLog &l, const Options &o) : state(s), log(l), opts(o)
    {
    }

    int64_t node_mtime(Node *n)
    {
        if (n->mtime < 0)
            n->mtime = stat_mtime(n->path);
        return n->mtime;
    }

    // Marks the edges needed for node n; false on a cycle.
    bool want(Node *n, std::vector<Node *> &stack)
    {
        Edge *e = n->in_edge;
        if (!e || e->wanted)
            return true;
        for (Node *s : stack) {
            if (s == n) {
                err = "dependency cycle: ";
                for (Node *t : stack)
                    err += t->path + " -> ";
                err += n->path;
                return false;
            }
        }
        stack.push_back(n);
        for (Node *i : e->inputs) {
            if (!want(i, stack))
                return false;
        }
        for (Node *v : e->validations) {
            if (!want(v, stack))
                return false;
        }
        stack.pop_back();
        e->wanted = true;
        wanted.push_back(e); // inputs first: a topological order
        if (!e->is_phony())
            total++;
        return true;
    }

    void compute_priorities()
    {
        for (Edge *e : wanted) {
            if (e->is_phony()) {
                e->weight = 0;
                continue;
            }
            auto it = log.entries.find(e->outputs[0]->path);
            if (it != log.entries.end() && it->second.duration_ms > 0)
                e->weight = it->second.duration_ms;
        }
        // wanted is in topological order: walk it backwards
        for (size_t k = wanted.size(); k-- > 0;) {
            Edge *e = wanted[k];
            int64_t best = 0;
            for (Node *o : e->outputs) {
                for (Edge *d : o->out_edges) {
                    if (d->wanted && d->path_weight > best)
                        best = d->path_weight;
                }
            }
            e->path_weight = e->weight + best;
        }
    }

    // An input's time for comparisons: a phony edge's output has the newest
    // of its inputs' times.
    int64_t input_mtime(Node *n)
    {
        if (n->in_edge && n->in_edge->is_phony() && node_mtime(n) == 0) {
            int64_t t = 0;
            for (Node *i : n->in_edge->inputs)
                t = std::max(t, input_mtime(i));
            return t;
        }
        return node_mtime(n);
    }

    std::string explain;

    // Whether edge e must run; false with err set when an input is missing.
    bool is_dirty(Edge *e, bool *dirty)
    {
        *dirty = false;
        int64_t oldest = INT64_MAX;
        for (Node *o : e->outputs) {
            o->mtime = -1;
            int64_t t = node_mtime(o);
            if (t == 0) {
                explain = "output " + o->path + " doesn't exist";
                *dirty = true;
                return true;
            }
            oldest = std::min(oldest, t);
        }
        size_t checked = e->explicit_ins + e->implicit_ins;
        for (size_t k = 0; k < checked; k++) {
            Node *i = e->inputs[k];
            int64_t t = input_mtime(i);
            if (t == 0 && !i->in_edge) {
                err = "'" + i->path + "', needed by '" + e->outputs[0]->path +
                      "', missing and no known rule to make it";
                return false;
            }
            if (t > oldest || (i->in_edge && i->in_edge->ran && t == 0)) {
                explain = "input " + i->path + " is newer than " +
                          e->outputs[0]->path;
                *dirty = true;
                return true;
            }
        }
        auto it = log.entries.find(e->outputs[0]->path);
        bool generator = !e->get("generator").empty();
        if (it == log.entries.end()) {
            if (!generator) {
                explain = "no log entry for " + e->outputs[0]->path;
                *dirty = true;
                return true;
            }
        } else if (!generator &&
                   it->second.command_hash != hash_command(e->command())) {
            explain = "command changed for " + e->outputs[0]->path;
            *dirty = true;
            return true;
        }
        // dependencies from the log (deps = gcc) or the depfile
        std::vector<std::string> deps;
        std::string depfile = e->get("depfile");
        if (e->get("deps") == "gcc") {
            if (it == log.entries.end()) {
                *dirty = true;
                explain = "no deps for " + e->outputs[0]->path;
                return true;
            }
            deps = it->second.deps;
        } else if (!depfile.empty()) {
            if (!read_depfile(depfile, &deps)) {
                explain = "depfile " + depfile + " missing";
                *dirty = true;
                return true;
            }
        }
        for (const std::string &d : deps) {
            Node *n = state.node(d);
            int64_t t = node_mtime(n);
            if (t == 0 || t > oldest) {
                explain = "dependency " + d + " changed";
                *dirty = true;
                return true;
            }
        }
        return true;
    }

    void on_done(Edge *e, std::vector<Edge *> &ready)
    {
        e->done = true;
        for (Node *o : e->outputs) {
            for (Edge *d : o->out_edges) {
                if (!d->wanted)
                    continue;
                if (--d->pending == 0)
                    ready.push_back(d);
            }
        }
    }

    // A compile without a prefix that succeeded: the source as it is may
    // use one from now on (scan.h).
    Verified verified;
    std::map<std::vector<std::string>, std::unique_ptr<Scanner>> scanners;

    void verify(const Finished &f)
    {
        std::vector<std::string> argv, options;
        std::string cwd, source, object;
        if (f.prefixed || f.edge->kind() != EdgeKind::Compile ||
            !compile_argv(f.edge, &argv, &cwd) || !cwd.empty())
            return;
        for (size_t i = 0; i < argv.size(); i++) {
            if (argv[i] == "-c" && i + 1 < argv.size())
                source = argv[++i];
            else if (argv[i] == "-o" && i + 1 < argv.size())
                object = argv[++i];
            else if (argv[i].rfind("-I", 0) == 0 ||
                     argv[i].rfind("-D", 0) == 0 ||
                     argv[i].rfind("-i", 0) == 0) {
                options.push_back(argv[i]);
                if ((argv[i] == "-I" || argv[i] == "-isystem" ||
                     argv[i] == "-iquote") &&
                    i + 1 < argv.size())
                    options.push_back(argv[++i]);
            }
        }
        if (source.empty() || object.empty())
            return;
        std::unique_ptr<Scanner> &scan = scanners[options];
        if (!scan)
            scan = std::make_unique<Scanner>(options);
        verified.set(object, scan->fingerprint(source));
    }

    void record(const Finished &f)
    {
        Edge *e = f.edge;
        LogEntry entry;
        entry.command_hash = hash_command(e->command());
        entry.duration_ms = f.duration_ms;
        entry.peak_rss_kb = f.peak_rss_kb;
        std::string depfile = e->get("depfile");
        if (e->get("deps") == "gcc" && !depfile.empty()) {
            read_depfile(depfile, &entry.deps);
            port::path_remove(depfile.c_str());
        }
        for (Node *o : e->outputs) {
            o->mtime = -1;
            entry.mtime = node_mtime(o);
            log.entries[o->path] = entry;
        }
        if (report)
            std::fprintf(report, "%s\t%s\t%lld\t%lld\t%lld\n",
                         edge_kind_name(e->kind()), e->outputs[0]->path.c_str(),
                         (long long)f.duration_ms, (long long)f.cpu_ms,
                         (long long)f.peak_rss_kb);
    }

    // Takes the ready compiles that can share a prefix out of waiting and
    // starts them (prefix.cpp).
    template <typename Order>
    void start_prefix_groups(std::vector<Edge *> &waiting, Runner &runner,
                             int jobs, Order by_priority)
    {
        std::vector<PrefixCompile> compiles;
        for (Edge *e : waiting) {
            PrefixCompile c;
            c.edge = e;
            if (!e->pool && e->kind() == EdgeKind::Compile &&
                e->get("rspfile").empty() && compile_argv(e, &c.argv, &c.cwd) &&
                c.cwd.empty())
                compiles.push_back(std::move(c));
        }
        std::vector<PrefixGroup> groups = plan_prefixes(compiles);
        if (groups.empty())
            return;
        for (const PrefixGroup &g : groups)
            for (const PrefixGroup::Member &m : g.members) {
                waiting.erase(
                    std::find(waiting.begin(), waiting.end(), m.edge));
                for (Node *o : m.edge->outputs)
                    make_parent_dirs(o->path);
                started++;
                std::printf("[%d/%d] CXX %s\n", started, total - clean,
                            m.object.c_str());
            }
        std::make_heap(waiting.begin(), waiting.end(), by_priority);
        runner.start_prefixed(std::move(groups), jobs, verified);
    }

    int run(const std::vector<Node *> &targets)
    {
        std::vector<Node *> stack;
        for (Node *t : targets) {
            if (!t->in_edge && node_mtime(t) == 0) {
                std::fprintf(stderr, "vbuild: error: unknown target '%s'\n",
                             t->path.c_str());
                return 1;
            }
            if (!want(t, stack)) {
                std::fprintf(stderr, "vbuild: error: %s\n", err.c_str());
                return 1;
            }
        }
        compute_priorities();
        std::vector<Edge *> ready;
        for (Edge *e : wanted) {
            e->pending = 0;
            for (Node *i : e->inputs) {
                if (i->in_edge && i->in_edge->wanted)
                    e->pending++;
            }
            if (e->pending == 0)
                ready.push_back(e);
        }
        if (!opts.report.empty()) {
            report = std::fopen(opts.report.c_str(), "w");
            if (report)
                std::fputs("kind\toutput\twall_ms\tcpu_ms\tpeak_rss_kb\n",
                           report);
        }
        int jobs = opts.jobs;
        if (jobs <= 0) {
            long n = sysconf(_SC_NPROCESSORS_ONLN);
            jobs = int(n) + 2;
        }
        port::task_budget_set(jobs);
        JobSlot::limit(jobs);
        Runner runner;
        int64_t t0 = now_ms();
        auto by_priority = [](Edge *a, Edge *b) {
            return a->path_weight < b->path_weight;
        };
        std::vector<Edge *> waiting; // dirty and ready, not started (heap)
        int64_t peak_job_rss = 0;
        std::string peak_job;
        bool stop = false;
        int64_t cpu_total = 0;

        for (;;) {
            // decide the ready edges: clean ones finish at once
            while (!ready.empty()) {
                Edge *e = ready.back();
                ready.pop_back();
                if (e->is_phony()) {
                    on_done(e, ready);
                    continue;
                }
                bool dirty = false;
                if (!is_dirty(e, &dirty)) {
                    std::fprintf(stderr, "vbuild: error: %s\n", err.c_str());
                    stop = true;
                    failures++;
                    break;
                }
                if (!dirty) {
                    finished++;
                    clean++;
                    on_done(e, ready);
                    continue;
                }
                if (opts.explain)
                    std::fprintf(stderr, "vbuild explain: %s\n",
                                 explain.c_str());
                waiting.push_back(e);
                std::push_heap(waiting.begin(), waiting.end(), by_priority);
            }
            if (opts.shared_prefix && !opts.dry_run && !stop &&
                runner.running == 0)
                start_prefix_groups(waiting, runner, jobs, by_priority);
            // start what the job limit and the pools allow (the edges and a
            // prefix batch's compiles share the limit's slots: JobSlot)
            std::vector<Edge *> held;
            while (!stop && !waiting.empty() &&
                   runner.direct_running() < jobs) {
                std::pop_heap(waiting.begin(), waiting.end(), by_priority);
                Edge *e = waiting.back();
                waiting.pop_back();
                if (e->pool && e->pool->depth > 0 &&
                    e->pool->running >= e->pool->depth) {
                    held.push_back(e);
                    continue;
                }
                started++;
                std::string desc = e->get("description");
                if (desc.empty() || opts.verbose)
                    desc = e->command();
                std::printf("[%d/%d] %s\n", started, total - clean,
                            desc.c_str());
                std::fflush(stdout);
                if (opts.dry_run) {
                    e->ran = true;
                    finished++;
                    on_done(e, ready);
                    continue;
                }
                for (Node *o : e->outputs)
                    make_parent_dirs(o->path);
                // the rule's response file, before its command reads it
                std::string rspfile = e->get("rspfile");
                if (!rspfile.empty()) {
                    make_parent_dirs(rspfile);
                    std::ofstream rsp(rspfile, std::ios::binary);
                    rsp << e->get("rspfile_content");
                    if (!rsp)
                        std::fprintf(stderr, "vbuild: error: cannot write %s\n",
                                     rspfile.c_str());
                }
                if (e->pool)
                    e->pool->running++;
                runner.start(e, e->command(), e->pool == &state.console);
            }
            for (Edge *e : held) {
                waiting.push_back(e);
                std::push_heap(waiting.begin(), waiting.end(), by_priority);
            }
            if (!ready.empty())
                continue;
            if (runner.running == 0)
                break;
            Finished f = runner.wait();
            Edge *e = f.edge;
            if (e->pool)
                e->pool->running--;
            finished++;
            ran_any = true;
            cpu_total += f.cpu_ms;
            if (f.peak_rss_kb > peak_job_rss) {
                peak_job_rss = f.peak_rss_kb;
                peak_job = e->outputs[0]->path;
            }
            if (f.status != 0) {
                std::string outs;
                for (size_t k = 0; k < e->explicit_outs; k++) {
                    if (k)
                        outs += ' ';
                    outs += e->outputs[k]->path;
                }
                std::printf("FAILED: %s\n%s\n", outs.c_str(),
                            e->command().c_str());
                std::fwrite(f.output.data(), 1, f.output.size(), stdout);
                std::fflush(stdout);
                failures++;
                if (opts.keep_going > 0 && failures >= opts.keep_going)
                    stop = true;
                continue;
            }
            std::fwrite(f.output.data(), 1, f.output.size(), stdout);
            std::fflush(stdout);
            e->ran = true;
            record(f);
            verify(f);
            on_done(e, ready);
        }
        if (report)
            std::fclose(report);
        if (!opts.dry_run)
            verified.save();
        std::string serr;
        if (!opts.dry_run && !log.save(&serr))
            std::fprintf(stderr, "vbuild: warning: %s\n", serr.c_str());
        if (failures) {
            if (stop)
                std::printf("vbuild: build stopped: subcommand failed.\n");
            else
                std::printf("vbuild: build stopped: cannot make progress due "
                            "to previous errors.\n");
            return 1;
        }
        if (!ran_any && started == 0) {
            if (opts.silent_no_work)
                return 0;
            std::printf("vbuild: no work to do.\n");
            return 0;
        }
        if (getenv("VBUILD_SUMMARY"))
            std::fprintf(stderr,
                         "vbuild: %d edges in %.2f s, cpu %.2f s, largest job "
                         "%lld MB (%s)\n",
                         started, (now_ms() - t0) / 1000.0, cpu_total / 1000.0,
                         (long long)(peak_job_rss / 1024), peak_job.c_str());
        return 0;
    }
};

} // namespace

int build(State &state, BuildLog &log, const std::vector<Node *> &targets,
          const Options &opts)
{
    Builder b(state, log, opts);
    return b.run(targets);
}

} // namespace vbuild
