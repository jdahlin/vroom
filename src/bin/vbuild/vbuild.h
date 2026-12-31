// vbuild: a drop-in ninja (doc/PLAN-build.md).  The manifest reader, the
// graph and an executor with ninja's semantics; the compiler is linked in
// (server.cpp).
//
// A prototype in hosted C++20 with the standard library, built with the host
// compiler (cmake --build --preset vbuild).
#pragma once

#include <pthread.h>
#include <sys/types.h>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace vbuild
{
// The build's -j: every compile and command vbuild runs holds one of these
// slots while it runs, whichever of its thread pools started it.  A holder
// takes no second one.
class JobSlot
{
  public:
    JobSlot()
    {
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [] { return free > 0; });
        free--;
    }
    ~JobSlot()
    {
        std::lock_guard<std::mutex> lock(mu);
        free++;
        cv.notify_one();
    }
    JobSlot(const JobSlot &) = delete;
    JobSlot &operator=(const JobSlot &) = delete;

    // before the first slot is taken
    static void limit(int jobs)
    {
        std::lock_guard<std::mutex> lock(mu);
        free = jobs;
    }

  private:
    static inline std::mutex mu;
    static inline std::condition_variable cv;
    static inline int free = 1;
};

// The calling thread is named ROLE:FILE, FILE's name up to its last dot, cut
// to the kernel's 15 characters: what top and a sampler show it doing
inline void name_thread(const char *role, const std::string &file)
{
#ifdef __linux__
    size_t slash = file.rfind('/');
    std::string base = file.substr(slash + 1);
    base = base.substr(0, base.rfind('.'));
    size_t dot = base.find('.');
    if (dot != std::string::npos)
        base = base.substr(dot + 1);
    std::string name = (std::string(role) + ':' + base).substr(0, 15);
    pthread_setname_np(pthread_self(), name.c_str());
#else
    (void)role;
    (void)file;
#endif
}

// A string with $-references, as read from the manifest: literal pieces and
// variable names alternate.
struct EvalString {
    struct Piece {
        std::string text;
        bool is_variable = false;
    };
    std::vector<Piece> pieces;
    void add_text(const std::string &s);
    void add_variable(const std::string &name);
    std::string unparsed() const;
};

struct Scope;

struct Rule {
    std::string name;
    std::map<std::string, EvalString> bindings;
};

struct Pool {
    std::string name;
    int depth = 0;
    int running = 0;
};

// A variable scope: the file's (and a subninja's child of it) or an edge's.
struct Scope {
    Scope *parent = nullptr;
    std::unordered_map<std::string, std::string> vars;
    std::unordered_map<std::string, std::unique_ptr<Rule>> rules;
    std::string lookup(const std::string &name) const;
    Rule *lookup_rule(const std::string &name);
};

struct Edge;

struct Node {
    std::string path;
    Edge *in_edge = nullptr;
    std::vector<Edge *> out_edges;
    // mtime in nanoseconds; -1 unknown, 0 missing
    int64_t mtime = -1;
    bool dirty = false;
};

enum class EdgeKind {
    Phony,
    Compile,
    Link,
    Archive,
    Tool,
    Shell,
};

const char *edge_kind_name(EdgeKind k);

struct Edge {
    Rule *rule = nullptr;
    Pool *pool = nullptr;
    Scope *env = nullptr; // the scope the edge was declared in
    std::map<std::string, std::string> bindings; // the edge's own, evaluated
    std::vector<Node *> inputs;  // explicit, then implicit, then order-only
    std::vector<Node *> outputs; // explicit, then implicit
    size_t explicit_ins = 0;
    size_t implicit_ins = 0;
    size_t order_only_ins = 0;
    size_t explicit_outs = 0;
    std::vector<Node *> validations;
    // State while building
    int pending = 0; // inputs not yet ready
    bool wanted = false;
    bool done = false;
    bool queued = false;
    bool ran = false;   // ran a command (outputs may have changed)
    int64_t weight = 1; // expected cost (from the log), for the critical path
    int64_t path_weight = 0; // longest weight from here to a wanted output
    // the file vbuild chose for the edge's group (choose-prefix.cpp), or empty
    std::string prefix;
    // the module- and import-declarations of its source, a line each, that its
    // compile shares the analysis of (share-imports.cpp)
    std::string imports;

    std::string get(const std::string &var) const; // edge, rule, scope
    std::string command() const
    {
        return get("command");
    }
    bool is_phony() const;
    EdgeKind kind() const;
};

struct State {
    Scope root;
    std::vector<std::unique_ptr<Scope>> scopes;
    std::vector<std::unique_ptr<Edge>> edges;
    std::unordered_map<std::string, std::unique_ptr<Node>> nodes;
    std::map<std::string, std::unique_ptr<Pool>> pools;
    std::vector<Node *> defaults;
    Rule phony;
    Pool console;

    State();
    Node *node(const std::string &path);
    Node *find(const std::string &path) const;
    std::vector<Node *> roots() const;
};

// Reads FILE (and its include/subninja files) into state; false with *err.
bool load_manifest(State &state, const std::string &file, std::string *err);

// What a dyndep file (ninja's, version 1) says of one edge: outputs and inputs
// only known once its sources were scanned.
struct DynamicDependency {
    Edge *edge = nullptr;
    std::vector<Node *> inputs;
};

// Reads the dyndep file: its outputs are added to their edges; the inputs, in
// *found, are for the caller, who knows what is built already.
bool load_dyndep(State &state, const std::string &file,
                 std::vector<DynamicDependency> *found, std::string *err);

std::string canonicalize_path(const std::string &path);

// Per output: the last command's hash and time and peak memory, and the
// dependencies its depfile named (deps = gcc), in .vbuild/log.
struct LogEntry {
    uint64_t command_hash = 0;
    int64_t mtime = 0;
    int64_t duration_ms = 0;
    int64_t peak_rss_kb = 0;
    std::vector<std::string> deps;
};

struct BuildLog {
    std::unordered_map<std::string, LogEntry> entries;
    std::string path;
    bool load(const std::string &dir, std::string *err);
    bool save(std::string *err) const;
};

struct Options {
    int jobs = 0;
    int keep_going = 1; // failures allowed before stopping (-k N; 0 = all)
    bool dry_run = false;
    bool verbose = false;
    bool explain = false;
    bool silent_no_work = false; // the manifest's own update
    // choose headers for compiles that name no -include file to share
    // (prefix_to_choose); an edge's `vbuild_prefix = none` is left out
    bool share_headers = false;
    bool no_share_headers = false; // even explicit -include groups
    unsigned verify_shared = 0;    // percentage of accepted jobs
    std::string report; // -d report: per-edge time and memory, as TSV
    bool quiet = false; // no summary at the build's end
};

// The prerequisites of a depfile (build.cpp).
bool read_depfile(const std::string &path, std::vector<std::string> *deps);

// The words of each command of a shell line (build.cpp); *simple: it is only
// commands joined by &&.
std::vector<std::vector<std::string>> split_commands(const std::string &cmd,
                                                     bool *simple);

// Compiles that differ only in the names of their files share the analysis
// of their -include files: a server compiles as far as the main file and
// forks a child for each (boundary-server.cpp, doc/PLAN-header-sharing.md)
enum class SharedResult {
    Alone,    // not a compile of a group, or the group's first
    Shared,   // the child's result is the compile's
    Missed,   // the child says its result is not the compile's: compiled alone
    Failed,   // the child failed: compiled alone, whose result it is
    NoServer, // the group's server did not get to a child: compiled alone
};
const char *shared_result_name(SharedResult result);
// How long, in seconds, a server may take to the boundary, and a child from
// there: it is ended then, and its compiles run alone (as when it is killed)
inline unsigned shared_time_limit = 300;

// What running an edge's command gave
struct Finished {
    Edge *edge;
    int status;
    std::string output;
    int64_t duration_ms;
    int64_t peak_rss_kb;
    int64_t cpu_ms;
    // a compile of a group: how it went as a child of the group's server
    SharedResult shared;
    std::string why; // missed: the reason, for the report
    // shared by the server of the command's own -include file alone, `why`:
    // what the one with more files missed for (SharedGroup::own)
    bool shared_own = false;
    // the CPU time of children whose result was not taken (not in cpu_ms)
    int64_t tried_cpu_ms = 0;
    int64_t started_ns = 0; // the time files changed then have
};

struct SharedJob {
    std::string main_file, output, depfile, depfile_target;
    // the group's server reads `prefix`, which the command does not name
    bool added = false;
    // added: the command has an -include or -include-pch of its own
    bool own_includes = false;
    // added: the macros of its -D options that are not in the key, by name
    std::map<std::string, std::string> defines;
};

// prefix: a file whose analysis the edge's compile may share though its
// command names no -include file (the edge's `vbuild_prefix`), or empty
bool shared_compile_key(const std::vector<std::string> &argv,
                        const std::string &cwd,
                        const std::vector<std::string> &sources,
                        const std::string &prefix, std::string *key,
                        SharedJob *job, const std::string &imports = {});
// The module-declaration and the import-declarations of named modules that the
// source at `path` has before anything but directives, one each.  Empty: none
// (share-imports.cpp)
std::vector<std::string> leading_imports(const std::string &path);
// an edge's vbuild_prefix, as a path that names it from anywhere
std::string added_prefix(const Edge *edge);

struct SharedGroup {
    std::mutex mu;
    // the server: where jobs are sent, and its process (none: -1, 0)
    int requests = -1;
    pid_t process = 0;
    // children the server now running has forked
    int forked = 0;
    bool disabled = false;
    // the servers that ended, and what they used
    int servers = 0;
    int64_t server_cpu_ms = 0, server_peak_rss_kb = 0;
    // the group's compiles that are dirty and not started (the builder's)
    int waiting = 0;
    bool begun = false;
    // ... and those not finished: the server ends with the last
    int unfinished = 0;
    // what its commands have in common (shared_compile_key)
    std::string key;
    // the -include file the server is given beyond the command's own, or
    // empty: a child's result is the compile's only if the unit has of the
    // file just what it includes itself (boundary-server.cpp, "added")
    std::string added;
    // the import-declarations each of its sources begins with (Edge::imports):
    // the server reads them before the boundary
    std::string imports;
    // the command the server runs, one of the group's, and its -D options
    // that others of the group may not have (SharedJob::defines)
    std::vector<std::string> argv;
    std::map<std::string, std::string> defines;
    // how many of the group's compiles, its first, have that command (or all,
    // each with one of its own): `added` is chosen for them
    size_t alike = 0;
    // `added` is vbuild's to choose, when the group's first compile starts
    bool choose = false;
    bool chosen = false; // ... and it was
    // added, and the commands have an -include file of their own: the group
    // that shares that alone, for the compiles that miss in this one
    SharedGroup *own = nullptr;
    int dropped = 0; // lines of it that did not compile

    ~SharedGroup();
    SharedResult compile(const std::string &cwd, const SharedJob &job,
                         Finished *r);
    void end();

  private:
    bool start(const std::string &cwd);
    SharedResult ask(const std::string &cwd, const SharedJob &job, Finished *r);
    void gone(pid_t served);
};

// One compile of a group whose prefix vbuild chooses: its words, directory
// and source, and what the log says it read last time (empty: never built)
struct PrefixScan {
    std::vector<std::string> argv;
    std::string cwd, source;
    std::vector<std::string> known;
};
// The lines of a chosen file whose headers do not compile there
struct LinesInError {
    size_t count = 0;
    int line[32] = {};
};

// The file of the library headers the group's sources include, written under
// `under`, or empty when they share none (choose-prefix.cpp); a few
// sources without `known` are asked with -M, `jobs` at a time
// (`group`: what tells the group's file from another's of the same text)
std::string choose_prefix(const std::vector<PrefixScan> &scans, int jobs,
                          const std::string &under, const std::string &group);
// Line `line` (from 1) of a chosen file is made empty; false when it is
bool drop_prefix_lines(const std::string &path, const LinesInError &lines);
// what stands for a group's prefix until it is chosen
inline const char *const prefix_to_choose = "<chosen>";

// `vbuild --compile COMPILER ARGS` (server.cpp), `vbuild --compile-server
// SECONDS COMPILER ARGS` (boundary-server.cpp) and `vbuild --link COMPILER
// ARGS` (link.cpp): a compile and a link, whatever compiler the command names.
int compile_driver(int argc, char **argv);
// a compile's stack: a deep expression nests as deep in the compiler
constexpr size_t compile_stack = size_t(16) << 20;
// --compile-each LIST JOBS: the compiles of LIST in this process, JOBS at a
// time.  LIST has of each the number of its words, then they, each ending in
// a NUL.  0 whatever the compiles give: they ran
int compile_each(int argc, char **argv);
int compile_server(int argc, char **argv);
int link_driver(int argc, char **argv);
// @FILE arguments replaced by FILE's words, FILE relative to dir (empty: here);
// false when one cannot be read or they nest too deeply (a cycle)
bool expand_response_files(const std::vector<std::string> &in,
                           std::vector<std::string> *out,
                           const std::string &dir = std::string(),
                           int depth = 0);

// Builds targets; returns the exit status.
int build(State &state, BuildLog &log, const std::vector<Node *> &targets,
          const Options &opts);

} // namespace vbuild
