// vbuild's command line: ninja's (-C, -f, -j, -k, -n, -v, -d, -t), so CMake,
// GN and Meson can run it as their ninja.  Run as `ninja` (argv[0]) it says
// so in --version as a ninja would.
#include "driver/link-time.h"
#include "ld/ld.h"
#include "port/fd.h"
#include "vbuild.h"

#if defined(__GLIBC__)
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace vbuild;

// The ninja version CMake and Meson check for.
static constexpr char kNinjaVersion[] = "1.12.1";

static void usage()
{
    std::fprintf(
        stderr,
        "usage: vbuild [options] [targets...]\n"
        "\n"
        "options:\n"
        "  --version      print the ninja version vbuild implements\n"
        "  -C DIR         change to DIR before doing anything else\n"
        "  -f FILE        the input build file [default=build.ninja]\n"
        "  -j N           run N jobs in parallel [default: CPUs + 2]\n"
        "  -k N           keep going until N jobs fail (0 means infinity)\n"
        "  -n             dry run (don't run commands but act like they "
        "succeeded)\n"
        "  -v             show all command lines while building\n"
        "  -d MODE        explain, or report=FILE (each edge's kind, time, "
        "peak memory)\n"
        "  --quiet        do not print the summary at the build's end\n"
        "  --share-headers\n"
        "                 analyse headers that many C++ files include once "
        "for all of them\n"
        "  --no-share-headers  disable all sharing, including -include\n"
        "  --verify-shared[=N%%]  compare accepted jobs with standalone "
        "compiles (default 100%%)\n"
        "  --shared-time-limit=SECONDS  end a shared compile that takes longer "
        "and compile\n"
        "                 the file alone [default=300]\n"
        "  -t TOOL        commands, compdb, targets, classify, recompact, "
        "clean, restat, cleandead\n");
}

static std::vector<Node *>
targets_from(State &state, const std::vector<std::string> &names, bool *ok)
{
    std::vector<Node *> out;
    *ok = true;
    for (const std::string &name : names) {
        std::string path = canonicalize_path(name);
        Node *n = state.find(path);
        if (!n && !path.empty() && path.back() == '^') {
            // foo.cpp^: the edges that take foo.cpp as input
            Node *src = state.find(path.substr(0, path.size() - 1));
            if (src && !src->out_edges.empty() &&
                !src->out_edges[0]->outputs.empty())
                n = src->out_edges[0]->outputs[0];
        }
        if (!n) {
            std::fprintf(stderr, "vbuild: error: unknown target '%s'\n",
                         name.c_str());
            *ok = false;
            return out;
        }
        out.push_back(n);
    }
    if (names.empty()) {
        if (!state.defaults.empty())
            out = state.defaults;
        else
            out = state.roots();
    }
    return out;
}

static void json_string(const std::string &s)
{
    std::putchar('"');
    for (char c : s) {
        if (c == '"' || c == '\\') {
            std::putchar('\\');
            std::putchar(c);
        } else if (c == '\n') {
            std::fputs("\\n", stdout);
        } else {
            std::putchar(c);
        }
    }
    std::putchar('"');
}

static int tool(State &state, const std::string &name,
                const std::vector<std::string> &args)
{
    if (name == "recompact" || name == "restat" || name == "cleandead")
        return 0; // vbuild's log needs neither; CMake calls them
    if (name == "clean") {
        int removed = 0;
        for (const auto &e : state.edges) {
            if (e->is_phony() || !e->get("generator").empty())
                continue;
            for (Node *o : e->outputs)
                removed += std::remove(o->path.c_str()) == 0;
            for (const char *file : {"depfile", "rspfile"}) {
                std::string p = e->get(file);
                if (!p.empty())
                    std::remove(p.c_str());
            }
        }
        std::printf("Cleaning... %d files.\n", removed);
        return 0;
    }
    if (name == "targets") {
        for (const auto &e : state.edges) {
            for (Node *o : e->outputs)
                std::printf("%s: %s\n", o->path.c_str(), e->rule->name.c_str());
        }
        return 0;
    }
    if (name == "commands" || name == "classify") {
        bool ok = false;
        std::vector<Node *> targets = targets_from(state, args, &ok);
        if (!ok)
            return 1;
        // every edge under the targets, inputs first
        std::vector<Edge *> order;
        std::unordered_map<Edge *, int> state_of; // 1 visiting, 2 done
        std::vector<std::pair<Edge *, size_t>> work;
        for (Node *t : targets) {
            if (t->in_edge && !state_of.count(t->in_edge))
                work.push_back({t->in_edge, 0});
            while (!work.empty()) {
                Edge *e = work.back().first;
                size_t &i = work.back().second;
                state_of[e] = 1;
                if (i < e->inputs.size()) {
                    Node *n = e->inputs[i++];
                    if (n->in_edge && !state_of.count(n->in_edge))
                        work.push_back({n->in_edge, 0});
                    continue;
                }
                state_of[e] = 2;
                order.push_back(e);
                work.pop_back();
            }
        }
        std::map<std::string, int> counts;
        for (Edge *e : order) {
            if (e->is_phony())
                continue;
            if (name == "commands") {
                std::printf("%s\n", e->command().c_str());
                continue;
            }
            const char *kind = edge_kind_name(e->kind());
            counts[kind]++;
            std::printf("%-8s %s\n", kind, e->outputs[0]->path.c_str());
        }
        if (name == "classify") {
            for (const auto &kv : counts)
                std::fprintf(stderr, "%s: %d\n", kv.first.c_str(), kv.second);
        }
        return 0;
    }
    if (name == "compdb") {
        char cwd[4096];
        if (!port::path_current_directory(cwd, sizeof cwd))
            return 1;
        std::printf("[");
        bool first = true;
        for (const auto &e : state.edges) {
            if (e->is_phony() || e->explicit_ins == 0)
                continue;
            if (!args.empty()) {
                bool match = false;
                for (const std::string &r : args)
                    match = match || r == e->rule->name;
                if (!match)
                    continue;
            }
            if (!first)
                std::printf(",");
            first = false;
            std::printf("\n  {\n    \"directory\": ");
            json_string(cwd);
            std::printf(",\n    \"command\": ");
            json_string(e->command());
            std::printf(",\n    \"file\": ");
            json_string(e->inputs[0]->path);
            std::printf(",\n    \"output\": ");
            json_string(e->outputs[0]->path);
            std::printf("\n  }");
        }
        std::printf("\n]\n");
        return 0;
    }
    std::fprintf(stderr, "vbuild: error: unknown tool '%s'\n", name.c_str());
    return 1;
}

int main(int argc, char **argv)
{
    ld::units_compile = driver::link_units_compile;
    // vbuild again, as the compiler and linker of one edge (build.cpp)
    if (argc > 2 && std::strcmp(argv[1], "--compile") == 0)
        return compile_driver(argc, argv);
    if (argc > 3 && std::strcmp(argv[1], "--compile-each") == 0)
        return compile_each(argc, argv);
    if (argc > 3 && (std::strcmp(argv[1], "--compile-server") == 0 ||
                     std::strcmp(argv[1], "--compile-server-added") == 0 ||
                     std::strcmp(argv[1], "--compile-server-imports") == 0))
        return compile_server(argc, argv);
    if (argc > 2 && std::strcmp(argv[1], "--link") == 0)
        return link_driver(argc, argv);
    Options opts;
    std::string file = "build.ninja";
    std::string tool_name;
    std::vector<std::string> rest;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto value = [&](const char *opt) -> std::string {
            if (a.size() > 2)
                return a.substr(2);
            if (i + 1 >= argc) {
                std::fprintf(stderr, "vbuild: option %s needs an argument\n",
                             opt);
                std::exit(1);
            }
            return argv[++i];
        };
        if (a == "--version") {
            std::printf("%s\n", kNinjaVersion);
            return 0;
        }
        if (a == "-h" || a == "--help") {
            usage();
            return 0;
        }
        if (!tool_name.empty()) {
            rest.push_back(a);
            continue;
        }
        if (a.rfind("-C", 0) == 0) {
            std::string dir = value("-C");
            if (port::path_change_directory(dir.c_str()) != 0) {
                std::fprintf(stderr, "vbuild: fatal: chdir to '%s': %s\n",
                             dir.c_str(), std::strerror(errno));
                return 1;
            }
        } else if (a.rfind("-f", 0) == 0) {
            file = value("-f");
        } else if (a.rfind("-j", 0) == 0) {
            opts.jobs = std::atoi(value("-j").c_str());
        } else if (a.rfind("-k", 0) == 0) {
            opts.keep_going = std::atoi(value("-k").c_str());
        } else if (a.rfind("-l", 0) == 0) {
            value("-l"); // load average: the scheduler's own budget decides
        } else if (a == "-n") {
            opts.dry_run = true;
        } else if (a == "-v" || a == "--verbose") {
            opts.verbose = true;
        } else if (a == "--quiet") {
            opts.quiet = true;
        } else if (a == "--share-headers") {
            opts.share_headers = true;
        } else if (a == "--no-share-headers") {
            opts.no_share_headers = true;
        } else if (a == "--verify-shared") {
            opts.verify_shared = 100;
        } else if (a.starts_with("--verify-shared=")) {
            std::string rate = a.substr(sizeof("--verify-shared=") - 1);
            if (rate.size() < 2 || rate.size() > 4 || rate.back() != '%' ||
                rate.find_first_not_of("0123456789") != rate.size() - 1 ||
                std::atoi(rate.c_str()) > 100) {
                std::fprintf(stderr,
                             "vbuild: expected --verify-shared=0%% to 100%%\n");
                return 1;
            }
            opts.verify_shared = static_cast<unsigned>(std::atoi(rate.c_str()));
        } else if (a.starts_with("--shared-time-limit=")) {
            int limit =
                std::atoi(a.c_str() + sizeof("--shared-time-limit=") - 1);
            if (limit <= 0) {
                std::fprintf(stderr, "vbuild: expected "
                                     "--shared-time-limit=SECONDS, above 0\n");
                return 1;
            }
            shared_time_limit = static_cast<unsigned>(limit);
        } else if (a.rfind("-d", 0) == 0) {
            std::string mode = value("-d");
            if (mode == "explain") {
                opts.explain = true;
            } else if (mode.rfind("report=", 0) == 0) {
                opts.report = mode.substr(7);
            } else if (mode == "stats" || mode == "keepdepfile" ||
                       mode == "keeprsp") {
            } else {
                std::fprintf(stderr,
                             "vbuild: error: unknown debug setting '%s'\n",
                             mode.c_str());
                return 1;
            }
        } else if (a.rfind("-t", 0) == 0) {
            tool_name = value("-t");
        } else if (a.rfind("-w", 0) == 0) {
            value("-w");
        } else if (!a.empty() && a[0] == '-' && a != "-") {
            std::fprintf(stderr, "vbuild: error: unknown option '%s'\n",
                         a.c_str());
            usage();
            return 1;
        } else {
            rest.push_back(a);
        }
    }

    for (int round = 0;; round++) {
        State state;
        std::string err;
        if (!load_manifest(state, file, &err)) {
            std::fprintf(stderr, "vbuild: error: %s\n", err.c_str());
            return 1;
        }
        if (!tool_name.empty())
            return tool(state, tool_name, rest);
        BuildLog log;
        if (!log.load(".", &err)) {
            std::fprintf(stderr, "vbuild: error: %s\n", err.c_str());
            return 1;
        }
        // The manifest first, if an edge makes it (CMake's and GN's
        // regeneration); a rebuilt manifest is read again.
        Node *self = state.find(canonicalize_path(file));
        if (round == 0 && self && self->in_edge && !opts.dry_run) {
            Options quiet = opts;
            quiet.silent_no_work = true;
            int st = build(state, log, {self}, quiet);
            if (st != 0)
                return st;
            if (self->in_edge->ran)
                continue;
            BuildLog again;
            again.load(".", &err);
            log = std::move(again);
        }
        bool ok = false;
        std::vector<Node *> targets = targets_from(state, rest, &ok);
        if (!ok)
            return 1;
        return build(state, log, targets, opts);
    }
}
