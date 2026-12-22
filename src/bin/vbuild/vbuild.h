// vbuild: a drop-in ninja (doc/PLAN-build.md).  The manifest reader, the
// graph and an executor with ninja's semantics.  C++ compiles that share
// headers fork from one process that has analysed them (prefix.cpp,
// server.cpp, with the compiler linked in); every other edge runs its
// command.  There is one mode: nothing selects it.
//
// A prototype in hosted C++20 with the standard library, built with the host
// compiler (cmake --build --preset vbuild).
#pragma once

#include <pthread.h>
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

class Verified; // scan.h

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
    bool shared_prefix = false;  // --shared-prefix
    bool silent_no_work = false; // the manifest's own update
    std::string report;          // -d report: per-edge time and memory, as TSV
};

// One compile of a shared-prefix batch (prefix.cpp): argv is the compiler's.
struct PrefixCompile {
    Edge *edge = nullptr;
    std::vector<std::string> argv;
    std::string cwd;
};

// A group of compiles that differ only in their files, and the headers enough
// of their sources include.
class Scanner;

struct PrefixGroup {
    std::shared_ptr<Scanner> scanner; // for these options
    std::vector<std::string> common;  // argv without the per-file words
    std::string header;               // the prefix file, written and checked
    struct Member {
        Edge *edge;
        std::string source, object, depfile, target;
    };
    std::vector<Member> members;
    std::vector<std::string> headers;
};

// The groups worth a prefix among the compiles; those not in one are left out.
std::vector<PrefixGroup> plan_prefixes(const std::vector<PrefixCompile> &all);
// Writes and checks the group's prefix, then compiles its members forked from
// it, calling done(member index, ok, output) for each.  Members it cannot
// compile are not reported.
void run_prefix_group(PrefixGroup &group, int jobs, Verified &verified,
                      void (*done)(void *, size_t, bool, std::string),
                      void *context);

// The prerequisites of a depfile (build.cpp).
bool read_depfile(const std::string &path, std::vector<std::string> *deps);

// The words of each command of a shell line (build.cpp); *simple: it is only
// commands joined by &&.
std::vector<std::vector<std::string>> split_commands(const std::string &cmd,
                                                     bool *simple);

// `vbuild --compile COMPILER ARGS` (server.cpp) and `vbuild --link COMPILER
// ARGS` (link.cpp): a compile and a link, whatever compiler the command names.
int compile_driver(int argc, char **argv);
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

uint64_t hash_command(const std::string &s);

} // namespace vbuild
