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
#include "common/hash.h"
#include "port/clock.h"
#include "port/fd.h"
#include "port/file.h"
#include "vbuild.h"

#include "port/task.h"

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
#include <unordered_set>

#include <spawn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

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

// what an edge runs: its command and, as in ninja, its response file's text,
// which the command names but does not show
uint64_t hash_command(const Edge *e)
{
    std::string s = e->command();
    std::string content = e->get("rspfile_content");
    if (!content.empty())
        s += ";rspfile=" + content;
    return common::hash_fnv1a(s.data(), s.size());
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
            w[i] == "-fsyntax-only" || w[i] == "-M" || w[i] == "-MM" ||
            w[i] == "--precompile")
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

// The paths of an edge's explicit inputs
std::vector<std::string> sources_of(const Edge *e)
{
    std::vector<std::string> paths;
    for (size_t i = 0; i < e->explicit_ins; i++)
        paths.push_back(e->inputs[i]->path);
    return paths;
}

// The words of a compile that shares its imports with its response files' in
// their place: CMake's tell it where the modules are
bool with_module_options(const std::string &cwd,
                         std::vector<std::string> *words)
{
    std::vector<std::string> expanded;
    if (!expand_response_files(*words, &expanded, cwd))
        return false;
    *words = std::move(expanded);
    return true;
}

// The module that a -fmodule-file=NAME=FILE is of
std::string module_named(const std::string &word)
{
    return word.substr(0, word.find('=', sizeof "-fmodule-file=" - 1));
}

// Fewer compiles than this do not make a group of their own when they can be
// in a larger one that shares fewer imports: a server costs what it shares
constexpr size_t import_group_least = 4;

// Move each accepted output aside on its own filesystem. The original
// command must see its original paths (including for debug info and -MT).
struct VerificationFile {
    std::string path, directory, saved;

    VerificationFile(const std::string &cwd, const std::string &name)
        : path(name)
    {
        if (path[0] != '/' && !cwd.empty())
            path = cwd + "/" + path;
        directory =
            path.substr(0, path.rfind('/') + 1) + ".vbuild-verify-XXXXXX";
    }

    // (-MF /dev/null: nothing is kept of it, so nothing is compared)
    bool is_discarded() const
    {
        struct stat st{};
        return lstat(path.c_str(), &st) == 0 && !S_ISREG(st.st_mode);
    }

    bool save()
    {
        if (!mkdtemp(directory.data()))
            return false;
        saved = directory + "/shared";
        if (rename(path.c_str(), saved.c_str()) == 0)
            return true;
        rmdir(directory.c_str());
        return false;
    }

    bool matches() const
    {
        port::MappedFile a, b;
        port::FileStat st{};
        return port::file_map(saved.c_str(), &a, &st) &&
               port::file_map(path.c_str(), &b, &st) && a.n == b.n &&
               (!a.n || !std::memcmp(a.p, b.p, a.n));
    }

    void discard() const
    {
        unlink(saved.c_str());
        rmdir(directory.c_str());
    }
};

// What a build did, printed at its end: what ran, the time and memory it took,
// and how much of the headers' analysis was shared
struct Summary {
    int64_t began = now_ms();
    size_t compiles = 0, others = 0;
    size_t shared = 0, shared_own = 0, missed = 0;
    int64_t cpu_ms = 0, tried_cpu_ms = 0, peak_rss_kb = 0;
    // of a miss, its reason's first word: how many files
    std::map<std::string, size_t> reasons;

    void add(const Finished &f)
    {
        cpu_ms += f.cpu_ms + f.tried_cpu_ms;
        tried_cpu_ms += f.tried_cpu_ms;
        peak_rss_kb = std::max(peak_rss_kb, f.peak_rss_kb);
        if (f.edge->kind() != EdgeKind::Compile) {
            others++;
            return;
        }
        compiles++;
        shared += f.shared == SharedResult::Shared;
        shared_own += f.shared_own;
        // (not one compiled alone because it was the only one, or whose
        // group had no server)
        const bool missed_all = f.shared == SharedResult::Missed ||
                                f.shared == SharedResult::Failed;
        missed += missed_all;
        if (missed_all || f.shared_own)
            reasons[f.shared == SharedResult::Failed
                        ? "failed"
                        : f.why.substr(0, f.why.find(' '))]++;
    }

    void print(const std::vector<std::unique_ptr<SharedGroup>> &groups) const
    {
        int servers = 0;
        int64_t server_cpu_ms = 0, server_peak_rss_kb = 0;
        for (const std::unique_ptr<SharedGroup> &g : groups) {
            servers += g->servers;
            server_cpu_ms += g->server_cpu_ms;
            server_peak_rss_kb =
                std::max(server_peak_rss_kb, g->server_peak_rss_kb);
        }
        std::printf("vbuild: %zu compiles and %zu other commands in %.1f s, "
                    "%.1f s of CPU time; largest process %lld MB\n",
                    compiles, others, double(now_ms() - began) / 1000,
                    double(cpu_ms + server_cpu_ms) / 1000,
                    (long long)std::max(peak_rss_kb, server_peak_rss_kb) /
                        1024);
        if (!servers)
            return;
        std::printf("vbuild: headers shared by %zu of %zu compiles", shared,
                    compiles);
        if (shared_own)
            std::printf(" (%zu of them only the -include file)", shared_own);
        std::printf(", %zu tried and compiled alone\n", missed);
        std::printf("vbuild: sharing took %d servers, %.1f s of CPU time, "
                    "largest %lld MB; %.1f s more in tries not used\n",
                    servers, double(server_cpu_ms) / 1000,
                    (long long)server_peak_rss_kb / 1024,
                    double(tried_cpu_ms) / 1000);
        std::vector<std::pair<size_t, std::string>> most;
        for (const auto &[reason, files] : reasons)
            most.emplace_back(files, reason);
        std::sort(most.rbegin(), most.rend());
        if (most.empty())
            return;
        std::printf("vbuild: not shared because of");
        const char *before = " ";
        for (size_t i = 0; i < most.size() && i < 4; i++) {
            std::printf("%s%s (%zu)", before, most[i].second.c_str(),
                        most[i].first);
            before = ", ";
        }
        std::printf("\n");
    }
};

struct Runner {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Finished> finished;
    int running = 0;

    // group: the edge is a compile that goes to its group's server
    void start(Edge *edge, const std::string &cmd, bool console,
               SharedGroup *group, unsigned rate)
    {
        const std::string &output = edge->outputs[0]->path;
        bool verify =
            group && rate &&
            common::hash_fnv1a(output.data(), output.size()) % 100 < rate;
        running++;
        std::thread([this, edge, cmd, console, group, verify]() {
            if (!edge->outputs.empty())
                name_thread("a", edge->outputs[0]->path);
            Finished r = run(edge, cmd, console, group, verify);
            std::lock_guard<std::mutex> lock(mu);
            finished.push_back(std::move(r));
            cv.notify_one();
        }).detach();
    }

    static Finished run(Edge *edge, const std::string &cmd, bool console,
                        SharedGroup *group, bool verify)
    {
        Finished r{edge, -1, std::string(), 0, 0, 0, SharedResult::Alone};
        JobSlot slot;
        int64_t t0 = now_ms();
        struct timespec started;
        clock_gettime(CLOCK_REALTIME_COARSE, &started);
        r.started_ns = int64_t(started.tv_sec) * 1000000000 + started.tv_nsec;
        if (group) {
            std::vector<std::string> words;
            std::string cwd, key;
            SharedJob job;
            if (compile_argv(edge, &words, &cwd) &&
                (edge->imports.empty() || with_module_options(cwd, &words)) &&
                shared_compile_key(words, cwd, sources_of(edge),
                                   added_prefix(edge), &key, &job,
                                   edge->imports))
                r.shared = group->compile(cwd, job, &r);
            if (r.shared != SharedResult::Shared && group->own) {
                SharedJob own;
                const std::string why = r.why;
                if (shared_compile_key(words, cwd, sources_of(edge), "", &key,
                                       &own))
                    r.shared = group->own->compile(cwd, own, &r);
                r.shared_own = r.shared == SharedResult::Shared;
                // (the first server's says more: this one is held to no table)
                if (r.shared_own || r.why.size() <= 1)
                    r.why = why;
            }
            if (r.shared == SharedResult::Shared) {
                if (verify)
                    verify_result(r, job, cwd, cmd, t0);
                r.duration_ms = now_ms() - t0;
                return r;
            }
        }
        return standalone(std::move(r), cmd, console, t0);
    }

    static void verify_result(Finished &r, const SharedJob &job,
                              const std::string &cwd, const std::string &cmd,
                              int64_t t0)
    {
        std::vector<VerificationFile> files;
        std::vector<const char *> kinds;
        if (!job.output.empty()) {
            files.emplace_back(cwd, job.output);
            kinds.push_back(" object");
        }
        if (!job.depfile.empty()) {
            files.emplace_back(cwd, job.depfile);
            kinds.push_back(" depfile");
        }
        for (size_t i = files.size(); i-- > 0;) {
            if (!files[i].is_discarded())
                continue;
            files.erase(files.begin() + ptrdiff_t(i));
            kinds.erase(kinds.begin() + ptrdiff_t(i));
        }
        for (size_t i = 0; i < files.size(); ++i) {
            if (!files[i].save()) {
                r.status = 1;
                r.output +=
                    "vbuild: cannot save shared output for verification: " +
                    files[i].path + "\n";
                if (i)
                    r.output +=
                        "shared object saved at " + files[0].saved + "\n";
                return;
            }
        }
        Finished plain = standalone(
            {r.edge, -1, {}, 0, 0, 0, SharedResult::Alone}, cmd, false, t0);
        r.cpu_ms += plain.cpu_ms;
        r.peak_rss_kb = std::max(r.peak_rss_kb, plain.peak_rss_kb);
        std::string differences;
        if (plain.status != r.status)
            differences += " exit status";
        if (plain.output != r.output)
            differences += " diagnostics";
        for (size_t i = 0; i < files.size(); ++i)
            if (!files[i].matches())
                differences += kinds[i];
        if (differences.empty()) {
            for (const VerificationFile &file : files)
                file.discard();
            r.why = "verified";
            return;
        }
        r.status = 1;
        r.output = "vbuild: shared verification failed for " + job.main_file +
                   " (differences:" + differences + ")\nshared diagnostics:\n" +
                   r.output + "\nstandalone diagnostics:\n" + plain.output +
                   "\n";
        for (const VerificationFile &file : files) {
            r.output += file.path + ": shared copy at " + file.saved + "\n";
            auto other = file.directory + "/standalone";
            if (rename(file.path.c_str(), other.c_str()) == 0)
                r.output += "standalone copy at " + other + "\n";
        }
    }

    static Finished standalone(Finished r, const std::string &cmd, bool console,
                               int64_t t0)
    {
        Edge *edge = r.edge;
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
    // the compiles that share their -include files' analysis, and each such
    // edge's group
    std::vector<std::unique_ptr<SharedGroup>> groups;
    std::unordered_map<Edge *, SharedGroup *> group_of;
    std::unordered_map<SharedGroup *, std::vector<Edge *>> to_choose;

    // Groups of two wanted compiles or more.  One whose command no other has
    // joins the largest group of commands that differ from it in -D options
    // only (SharedJob::defines)
    void find_groups()
    {
        // the wanted compiles of one command
        struct Command {
            std::vector<std::string> argv;
            std::string added;
            std::string own_key; // of the group that shares its own -include
            std::vector<Edge *> edges;
        };
        std::unordered_map<
            std::string, std::map<std::map<std::string, std::string>, Command>>
            commands;
        for (Edge *e : wanted) {
            std::vector<std::string> words;
            std::string cwd, key;
            SharedJob job;
            if (e->get("vbuild_prefix") == "none")
                continue;
            std::string prefix = added_prefix(e);
            if (prefix.empty() && opts.share_headers)
                prefix = prefix_to_choose;
            if (compile_argv(e, &words, &cwd) &&
                shared_compile_key(words, cwd, sources_of(e), prefix, &key,
                                   &job)) {
                Command &command = commands[key][job.defines];
                if (command.edges.empty()) {
                    command.argv = words;
                    if (job.added)
                        command.added = prefix;
                    SharedJob own;
                    if (job.own_includes)
                        shared_compile_key(words, cwd, sources_of(e), "",
                                           &command.own_key, &own);
                }
                command.edges.push_back(e);
            }
        }
        for (auto &[key, by_defines] : commands) {
            SharedGroup *largest = nullptr;
            size_t most = 0;
            std::vector<Edge *> alone;
            for (auto &[defines, command] : by_defines) {
                if (command.edges.size() < 2) {
                    alone.push_back(command.edges[0]);
                    continue;
                }
                SharedGroup *made =
                    make_group(key, command.argv, defines, command.added);
                add_to_group(made, command.edges);
                if (!command.own_key.empty())
                    made->own =
                        make_group(command.own_key, command.argv, {}, "");
                made->alike = command.edges.size();
                if (command.edges.size() > most) {
                    most = command.edges.size();
                    largest = made;
                }
            }
            if (!largest && alone.size() > 1) {
                auto &[defines, command] = *by_defines.begin();
                largest = make_group(key, command.argv, defines, command.added);
                largest->alike = alone.size();
            }
            if (largest)
                add_to_group(largest, alone);
        }
    }

    // The wanted compiles no dyndep file is of whose command says itself where
    // the modules are.  (A response file or a source that the build makes may
    // not be there yet, or be the last build's.)
    std::vector<Edge *> edges_naming_modules() const
    {
        std::vector<Edge *> found;
        for (Edge *e : wanted) {
            std::vector<std::string> words;
            std::string cwd;
            if (!e->get("dyndep").empty() || !compile_argv(e, &words, &cwd))
                continue;
            bool names = false, responds = false;
            for (const std::string &word : words) {
                names = names || word.starts_with("-fmodule-file=") ||
                        word.starts_with("-fprebuilt-module-path=");
                responds = responds || word.starts_with("@");
            }
            for (size_t i = 0; i < e->explicit_ins; i++)
                responds = responds || e->inputs[i]->in_edge;
            if (names && !responds)
                found.push_back(e);
        }
        return found;
    }

    // Groups of two compiles or more, of those whose dyndep file is there now
    // (which modules they import is known, and where those will be) or whose
    // command names the modules, whose sources have the same imports, or the
    // same first ones.  The most that a group can share comes first
    void find_import_groups(const std::vector<Edge *> &edges)
    {
        if (opts.dry_run || opts.no_share_headers)
            return;
        struct Compile {
            Edge *edge;
            std::vector<std::string> argv, sources, modules, lines;
            std::string cwd;
        };
        std::vector<Compile> compiles;
        size_t most = 0;
        for (Edge *e : edges) {
            Compile c{.edge = e, .sources = sources_of(e)};
            std::vector<std::string> words;
            if (!e->wanted || group_of.contains(e) || c.sources.size() != 1 ||
                e->get("vbuild_prefix") == "none" ||
                !compile_argv(e, &words, &c.cwd))
                continue;
            c.lines = leading_imports(c.sources[0]);
            if (c.lines.empty() || !with_module_options(c.cwd, &words))
                continue;
            // (one for a module that a compile does not import means nothing
            // to it: the server has those of all its compiles)
            for (std::string &word : words) {
                if (word.rfind("-fmodule-file=", 0) == 0)
                    c.modules.push_back(std::move(word));
                else
                    c.argv.push_back(std::move(word));
            }
            most = std::max(most, c.lines.size());
            compiles.push_back(std::move(c));
        }
        for (size_t count = most; count > 0; count--) {
            std::map<std::string, std::vector<Compile *>> commands;
            for (Compile &c : compiles) {
                if (group_of.contains(c.edge) || c.lines.size() < count)
                    continue;
                std::string key, imports;
                SharedJob job;
                for (size_t i = 0; i < count; i++)
                    imports += c.lines[i];
                if (!shared_compile_key(c.argv, c.cwd, c.sources, std::string(),
                                        &key, &job, imports))
                    continue;
                commands[key].push_back(&c);
            }
            for (auto &[key, all] : commands)
                if (all.size() >= import_group_least || count == 1)
                    make_import_group(key, all, count);
        }
    }

    // (a compile that has another file for a module of the group is left out)
    template <typename Compile>
    void make_import_group(const std::string &key,
                           const std::vector<Compile *> &all, size_t count)
    {
        std::map<std::string, std::string> files;
        std::vector<Edge *> edges;
        for (const Compile *c : all) {
            bool same = true;
            for (const std::string &word : c->modules) {
                auto known = files.find(module_named(word));
                same = same && (known == files.end() || known->second == word);
            }
            if (!same)
                continue;
            for (const std::string &word : c->modules)
                files[module_named(word)] = word;
            edges.push_back(c->edge);
        }
        if (edges.size() < 2)
            return;
        std::vector<std::string> argv = all[0]->argv;
        for (const auto &[name, word] : files)
            argv.push_back(word);
        SharedGroup *made = make_group(key, argv, {}, "");
        for (size_t i = 0; i < count; i++)
            made->imports += all[0]->lines[i];
        for (Edge *e : edges)
            e->imports = made->imports;
        made->alike = edges.size();
        add_to_group(made, edges);
    }

    SharedGroup *make_group(const std::string &key,
                            const std::vector<std::string> &argv,
                            const std::map<std::string, std::string> &defines,
                            const std::string &added)
    {
        groups.push_back(std::make_unique<SharedGroup>());
        SharedGroup *made = groups.back().get();
        made->key = key;
        for (const auto &[name, value] : defines)
            made->key += '\0' + name + "=" + value;
        made->argv = argv;
        made->defines = defines;
        made->added = added;
        made->choose = added == prefix_to_choose;
        return made;
    }

    void add_to_group(SharedGroup *to, const std::vector<Edge *> &edges)
    {
        for (Edge *e : edges) {
            group_of[e] = to;
            to->unfinished++;
            if (to->choose)
                to_choose[to].push_back(e);
        }
    }

    // The group's prefix, chosen when its first compile starts (the build
    // that has nothing to compile reads no source); false: it has none, and
    // its compiles run alone
    bool choose(SharedGroup *group, int jobs)
    {
        std::vector<Edge *> edges = std::move(to_choose[group]);
        to_choose.erase(group);
        std::vector<PrefixScan> scans;
        // (not of those that joined it: their macros are others)
        for (size_t i = 0; i < group->alike; i++) {
            Edge *e = edges[i];
            PrefixScan scan;
            std::vector<std::string> sources = sources_of(e);
            if (!compile_argv(e, &scan.argv, &scan.cwd) || sources.empty())
                continue;
            scan.source = sources[0];
            auto logged = log.entries.find(e->outputs[0]->path);
            if (logged != log.entries.end())
                scan.known = logged->second.deps;
            scans.push_back(std::move(scan));
        }
        group->choose = false;
        group->chosen = true;
        group->added = choose_prefix(
            scans, jobs, log.path.substr(0, log.path.rfind('/')), group->key);
        for (Edge *e : edges) {
            e->prefix = group->added;
            if (group->added.empty() && !group->own)
                group_of.erase(e);
        }
        // (nothing beyond the commands' own file: the group shares that)
        return !group->added.empty() || group->own;
    }

    SharedGroup *group(Edge *e) const
    {
        auto it = group_of.find(e);
        if (it == group_of.end())
            return nullptr;
        return it->second;
    }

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
        // restat: a command that leaves its output alone was run all the same
        auto ran = log.entries.find(e->outputs[0]->path);
        if (ran != log.entries.end() && !e->get("restat").empty())
            oldest = std::max(oldest, ran->second.mtime);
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
        } else if (!generator && it->second.command_hash != hash_command(e)) {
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

    // The dyndep files wanted edges name, each with those edges.
    std::unordered_map<Node *, std::vector<Edge *>> dyndeps;

    void find_dyndeps(size_t from)
    {
        for (size_t k = from; k < wanted.size(); k++) {
            std::string file = wanted[k]->get("dyndep");
            if (!file.empty())
                dyndeps[state.node(canonicalize_path(file))].push_back(
                    wanted[k]);
        }
    }

    // How many of the edge's inputs are still to be built.
    static int inputs_awaited(const Edge *e)
    {
        int awaited = 0;
        for (Node *i : e->inputs) {
            if (i->in_edge && i->in_edge->wanted && !i->in_edge->done)
                awaited++;
        }
        return awaited;
    }

    // The dyndep file n is up to date: what it says of its edges, which all
    // wait for it, and of what those now need.
    bool load_dynamic(Node *n, std::vector<Edge *> &ready)
    {
        auto named = dyndeps.find(n);
        if (named == dyndeps.end())
            return true;
        std::vector<Edge *> waiting_for = std::move(named->second);
        dyndeps.erase(named);
        std::vector<DynamicDependency> found;
        if (!load_dyndep(state, n->path, &found, &err))
            return false;
        for (const Edge *e : waiting_for) {
            bool is_named = false;
            for (const DynamicDependency &one : found)
                is_named = is_named || one.edge == e;
            if (!is_named) {
                err = "'" + e->outputs[0]->path +
                      "' not mentioned in its dyndep file '" + n->path + "'";
                return false;
            }
        }
        size_t from = wanted.size();
        for (DynamicDependency &one : found) {
            Edge *e = one.edge;
            size_t at = e->explicit_ins + e->implicit_ins;
            e->inputs.insert(e->inputs.begin() + ptrdiff_t(at),
                             one.inputs.begin(), one.inputs.end());
            e->implicit_ins += one.inputs.size();
            for (Node *i : one.inputs)
                i->out_edges.push_back(e);
        }
        for (Edge *e : waiting_for) {
            for (Node *i : e->inputs) {
                std::vector<Node *> stack = e->outputs;
                if (!want(i, stack))
                    return false;
            }
        }
        // (cycles among edges that were wanted before)
        for (Edge *e : waiting_for) {
            if (!acyclic(e))
                return false;
        }
        find_dyndeps(from);
        find_import_groups(waiting_for);
        for (Edge *e : waiting_for)
            e->pending = inputs_awaited(e);
        for (size_t k = from; k < wanted.size(); k++) {
            wanted[k]->pending = inputs_awaited(wanted[k]);
            if (wanted[k]->pending == 0)
                ready.push_back(wanted[k]);
        }
        return true;
    }

    // Whether no input of e, directly or not, is made by e.
    bool acyclic(Edge *e)
    {
        std::vector<Edge *> todo{e};
        std::unordered_set<Edge *> met;
        while (!todo.empty()) {
            Edge *at = todo.back();
            todo.pop_back();
            for (Node *i : at->inputs) {
                Edge *made_by = i->in_edge;
                if (!made_by || made_by->done)
                    continue;
                if (made_by == e) {
                    err = "dependency cycle: " + i->path + " -> " +
                          at->outputs[0]->path;
                    return false;
                }
                if (met.insert(made_by).second)
                    todo.push_back(made_by);
            }
        }
        return true;
    }

    // Edge e is up to date; false with err set when a dyndep file it made is
    // wrong.
    bool on_done(Edge *e, std::vector<Edge *> &ready)
    {
        if (!opts.dry_run) {
            for (size_t k = 0; k < e->outputs.size(); k++) {
                if (!load_dynamic(e->outputs[k], ready))
                    return false;
            }
        }
        e->done = true;
        for (Node *o : e->outputs) {
            for (Edge *d : o->out_edges) {
                if (!d->wanted)
                    continue;
                if (--d->pending == 0)
                    ready.push_back(d);
            }
        }
        return true;
    }

    void record(const Finished &f)
    {
        Edge *e = f.edge;
        LogEntry entry;
        entry.command_hash = hash_command(e);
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
            if (!e->get("restat").empty())
                entry.mtime = std::max(entry.mtime, f.started_ns);
            log.entries[o->path] = entry;
        }
        const char *shared = shared_result_name(f.shared);
        if (f.shared_own)
            shared = "shared-own";
        if (report)
            std::fprintf(report, "%s\t%s\t%lld\t%lld\t%lld\t%s\t%s\n",
                         edge_kind_name(e->kind()), e->outputs[0]->path.c_str(),
                         (long long)f.duration_ms, (long long)f.cpu_ms,
                         (long long)f.peak_rss_kb, f.why.c_str(), shared);
    }

    bool give_up()
    {
        std::fprintf(stderr, "vbuild: error: %s\n", err.c_str());
        failures++;
        return true;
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
        std::vector<Edge *> ready;
        find_dyndeps(0);
        // the dyndep files no edge makes
        for (size_t k = 0; k < wanted.size(); k++) {
            std::string file = wanted[k]->get("dyndep");
            if (file.empty())
                continue;
            Node *n = state.node(canonicalize_path(file));
            if (!n->in_edge && !load_dynamic(n, ready)) {
                std::fprintf(stderr, "vbuild: error: %s\n", err.c_str());
                return 1;
            }
        }
        ready.clear();
        compute_priorities();
        if (!opts.dry_run && !opts.no_share_headers)
            find_groups();
        find_import_groups(edges_naming_modules());
        for (Edge *e : wanted) {
            e->pending = inputs_awaited(e);
            if (e->pending == 0)
                ready.push_back(e);
        }
        if (!opts.report.empty()) {
            report = std::fopen(opts.report.c_str(), "w");
            if (report)
                std::fputs(
                    "kind\toutput\twall_ms\tcpu_ms\tpeak_rss_kb\twhy\tshared\n",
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
        auto by_priority = [](Edge *a, Edge *b) {
            return a->path_weight < b->path_weight;
        };
        std::vector<Edge *> waiting; // dirty and ready, not started (heap)
        Summary summary;
        bool stop = false;

        for (;;) {
            // decide the ready edges: clean ones finish at once
            while (!ready.empty()) {
                Edge *e = ready.back();
                ready.pop_back();
                if (e->is_phony()) {
                    if (!on_done(e, ready))
                        stop = give_up();
                    continue;
                }
                bool dirty = false;
                if (!is_dirty(e, &dirty)) {
                    stop = give_up();
                    break;
                }
                if (!dirty) {
                    finished++;
                    clean++;
                    if (!on_done(e, ready))
                        stop = give_up();
                    continue;
                }
                if (opts.explain)
                    std::fprintf(stderr, "vbuild explain: %s\n",
                                 explain.c_str());
                waiting.push_back(e);
                std::push_heap(waiting.begin(), waiting.end(), by_priority);
                if (SharedGroup *g = group(e))
                    g->waiting++;
            }
            // start what the job limit and the pools allow (JobSlot)
            std::vector<Edge *> held;
            while (!stop && !waiting.empty() && runner.running < jobs) {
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
                    if (!on_done(e, ready))
                        stop = give_up();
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
                // a group's server is for two compiles or more: the first
                // goes to it when another waits (an edit of one file
                // compiles as it did)
                SharedGroup *g = group(e);
                // (chosen once a second compile of the group waits)
                if (g && g->choose && g->waiting > 1 &&
                    !choose(g, std::max(jobs - runner.running, 1)))
                    g = nullptr;
                if (g) {
                    g->waiting--;
                    if (!g->begun && g->waiting == 0)
                        g = nullptr;
                    else
                        g->begun = true;
                }
                runner.start(e, e->command(), e->pool == &state.console, g,
                             opts.verify_shared);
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
            if (auto in = group_of.find(e);
                in != group_of.end() && --in->second->unfinished == 0) {
                in->second->end();
                if (in->second->own)
                    in->second->own->end();
            }
            summary.add(f);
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
            if (!on_done(e, ready))
                stop = give_up();
        }
        // the servers end; what each group's used, a row of its own
        for (const std::unique_ptr<SharedGroup> &g : groups) {
            g->end();
            if (report && g->servers)
                std::fprintf(report, "boundary\t%d\t0\t%lld\t%lld\t\t-\n",
                             g->servers, (long long)g->server_cpu_ms,
                             (long long)g->server_peak_rss_kb);
        }
        if (report)
            std::fclose(report);
        if (ran_any && !opts.quiet && !opts.dry_run && !opts.silent_no_work)
            summary.print(groups);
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
