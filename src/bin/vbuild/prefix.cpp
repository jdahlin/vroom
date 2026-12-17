// Shared prefixes (doc/PLAN-build.md): C++ compiles with the same options
// fork from one process that has analysed the headers they share
// (server.cpp).  Which headers: those enough of their sources reach by their
// #include lines (scan.h).
#include "port/fd.h"
#include "vbuild.h"

#include "driver/driver.h"
#include "frontend/cplusplus/compile.h"
#include "scan.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_set>

#include <elf.h>
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

namespace vbuild
{

namespace
{

// the headers a group's prefix takes are in at least this many of its
// compiles, and a group smaller than twice that is not worth a prefix
const size_t kShared = 10;
// headers dropped from a prefix before giving it up
const int kDrops = 60;
// the failing tries before each header is compiled alone
const int kTries = 4;

bool ends_with(const std::string &s, const char *suffix)
{
    std::string t = suffix;
    return s.size() >= t.size() &&
           s.compare(s.size() - t.size(), t.size(), t) == 0;
}

bool is_header(const std::string &path)
{
    return ends_with(path, ".h") || ends_with(path, ".hh") ||
           ends_with(path, ".hpp") || ends_with(path, ".hxx");
}

std::string absolute(const std::string &path)
{
    char *p = port::path_real(path.c_str(), nullptr);
    if (!p)
        return std::string();
    std::string out = p;
    std::free(p);
    return out;
}

// starts vbuild's compiler on the compiler command argv, its output to OUT
// and ERR; the process, or -1
pid_t spawn(const std::vector<std::string> &argv, int out, int err)
{
    // the prefix server is vbuild itself; anything else is a compiler command
    std::vector<std::string> words = {"vbuild", "--compile"};
    size_t from = 0;
    if (argv.size() > 1 && argv[1] == "--prefix-server") {
        words.pop_back();
        from = 1;
    }
    words.insert(words.end(), argv.begin() + from, argv.end());
    std::vector<char *> a;
    for (const std::string &s : words)
        a.push_back(const_cast<char *>(s.c_str()));
    a.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, out, 1);
    posix_spawn_file_actions_adddup2(&fa, err, 2);
    pid_t pid = -1;
    if (posix_spawn(&pid, "/proc/self/exe", &fa, nullptr, a.data(), environ) !=
        0)
        pid = -1;
    posix_spawn_file_actions_destroy(&fa);
    return pid;
}

// argv run by vcc on this thread, its output to FD: the job's status
int compile_here(std::vector<std::string> argv, int fd)
{
    std::vector<char *> a;
    a.reserve(argv.size() + 1);
    for (std::string &s : argv)
        a.push_back(s.data());
    a.push_back(nullptr);
    driver::Environment env = {};
    env.outfd = fd;
    env.errfd = fd;
    JobSlot slot;
    return driver::job_run(static_cast<int>(argv.size()), a.data(), &env);
}

std::string slurp(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void write_prefix(const std::string &path,
                  const std::vector<std::string> &headers, size_t count)
{
    std::ofstream f(path, std::ios::binary);
    for (size_t i = 0; i < count; i++)
        f << "#include \"" << headers[i] << "\"\n";
}

// Whether an object defines nothing a program would load.  A header with a
// variable that is emitted wherever it is included (its initializer may call
// what the file never links) must not reach files that did not include it
// (PLAN-cxx-snapshot.md 3.2, 5).
bool emits_nothing(const std::string &object)
{
    std::string o = slurp(object);
    Elf64_Ehdr h;
    if (o.size() < sizeof h)
        return false;
    std::memcpy(&h, o.data(), sizeof h);
    if (std::memcmp(h.e_ident, ELFMAG, SELFMAG) != 0)
        return false;
    for (size_t i = 0; i < h.e_shnum; i++) {
        Elf64_Shdr s;
        size_t at = h.e_shoff + i * sizeof s;
        if (at + sizeof s > o.size())
            return false;
        std::memcpy(&s, o.data() + at, sizeof s);
        if ((s.sh_flags & SHF_ALLOC) && s.sh_size && s.sh_type != SHT_NOTE &&
            s.sh_type != SHT_X86_64_UNWIND)
            return false;
    }
    return true;
}

// Whether a file that includes only header compiles to an object with nothing
// in it; *errors its output.  The check's files are named from stem.
bool compiles(const PrefixGroup &g, const std::string &header,
              const std::string &stem, std::string *errors)
{
    std::string main = stem + ".check.cpp", log = stem + ".log";
    std::ofstream(main) << "#include \"" << header << "\"\n";
    std::vector<std::string> argv = g.common;
    std::string object = stem + ".check.o";
    // (header_in_error reads clang's form of a diagnostic)
    argv.insert(argv.end(),
                {"-fdiagnostics-style=clang", "-c", main, "-o", object});
    int fd = port::file_create(log.c_str(), 0666);
    int status = compile_here(argv, fd);
    port::file_close(fd);
    *errors = slurp(log);
    return status == 0 && emits_nothing(object);
}

bool newer(const port::FileStat &a, const port::FileStat &b)
{
    return a.st_mtim.tv_sec > b.st_mtim.tv_sec ||
           (a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
            a.st_mtim.tv_nsec > b.st_mtim.tv_nsec);
}

// whether every header PREFIX includes is no newer than STAMP
bool unchanged_since(const std::string &prefix, const std::string &stamp)
{
    port::FileStat checked, now;
    std::ifstream f(prefix);
    if (!f || port::path_stat(stamp.c_str(), &checked) != 0)
        return false;
    std::string line;
    while (std::getline(f, line)) {
        size_t from = line.find('"'), to = line.rfind('"');
        if (from == std::string::npos || to <= from)
            return false;
        std::string header = line.substr(from + 1, to - from - 1);
        if (port::path_stat(header.c_str(), &now) != 0 || newer(now, checked))
            return false;
    }
    return true;
}

// The headers that do not compile by themselves, or emit something, go: each
// tried alone, jobs at a time.  Finding them in the whole prefix takes a
// compile of all of it for each step of a search.
void drop_unfit(PrefixGroup &g, int jobs)
{
    std::vector<char> fit(g.headers.size(), 0);
    std::atomic<size_t> next{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < jobs && size_t(t) < g.headers.size(); t++)
        threads.emplace_back([&, t] {
            std::string stem = g.header + "." + std::to_string(t), errors;
            for (size_t i = next++; i < g.headers.size(); i = next++)
                fit[i] = compiles(g, g.headers[i], stem, &errors);
            for (const char *end : {".check.cpp", ".check.o", ".log"})
                std::remove((stem + end).c_str());
        });
    for (std::thread &t : threads)
        t.join();
    size_t kept = 0;
    for (size_t i = 0; i < g.headers.size(); i++)
        if (fit[i])
            g.headers[kept++] = g.headers[i];
    g.headers.resize(kept);
}

// The header of the prefix the first error is in: the first of its lines,
// the include chain ("In file included from P:N:") before the error's own,
// that names one of them; headers.size() if none does.
size_t header_in_error(const std::vector<std::string> &headers,
                       const std::string &errors)
{
    std::istringstream lines(errors);
    std::string line;
    while (std::getline(lines, line)) {
        size_t at = line.find(" from ");
        std::string path = line;
        if (at != std::string::npos && line.find("error:") == std::string::npos)
            path = line.substr(at + 6);
        path = absolute(path.substr(0, path.find(':')));
        for (size_t i = 0; i < headers.size() && !path.empty(); i++)
            if (headers[i] == path)
                return i;
        if (line.find("error:") != std::string::npos)
            break;
    }
    return headers.size();
}

// Headers that do not compile after the ones before them are left out: the
// one the first error names, else the first whose addition fails.
bool make_prefix(PrefixGroup &g, int jobs)
{
    std::string errors;
    // the prefix found last time stands while none of its headers is newer
    // than that: the log of a prefix build names more headers each time
    std::string found = g.header + ".found";
    if (unchanged_since(g.header, found))
        return true;
    // Nearly every header fits, so the whole prefix is tried as it is, a few
    // headers that fail are dropped by name, and only when that does not
    // find the way is each header compiled alone (as many compiles as
    // headers)
    bool checked_alone = false;
    for (int drops = 0; drops <= kDrops; drops++) {
        if (drops == kTries && !checked_alone) {
            checked_alone = true;
            drop_unfit(g, jobs);
            if (g.headers.empty())
                return false;
        }
        write_prefix(g.header, g.headers, g.headers.size());
        if (compiles(g, absolute(g.header), g.header, &errors)) {
            std::ofstream(found, std::ios::binary) << g.headers.size() << "\n";
            return true;
        }
        size_t bad = header_in_error(g.headers, errors);
        // no header named: the check of each alone is cheaper than looking
        // for it by halves
        if (bad == g.headers.size() && !checked_alone) {
            drops = kTries - 1;
            continue;
        }
        if (bad == g.headers.size()) {
            size_t low = 0, high = g.headers.size();
            while (high - low > 1) {
                size_t mid = (low + high) / 2;
                write_prefix(g.header, g.headers, mid);
                if (compiles(g, absolute(g.header), g.header, &errors))
                    low = mid;
                else
                    high = mid;
            }
            bad = low;
        }
        if (bad >= g.headers.size())
            return false;
        g.headers.erase(g.headers.begin() + long(bad));
    }
    return false;
}

} // namespace

std::vector<PrefixGroup> plan_prefixes(const std::vector<PrefixCompile> &all)
{
    std::map<std::vector<std::string>, PrefixGroup> groups;
    for (const PrefixCompile &c : all) {
        PrefixGroup::Member m{c.edge, "", "", "", ""};
        std::vector<std::string> common;
        bool usable = true;
        for (size_t i = 0; i < c.argv.size(); i++) {
            const std::string &a = c.argv[i];
            bool more = i + 1 < c.argv.size();
            if (a == "-c" && more)
                m.source = c.argv[++i];
            else if (a == "-o" && more)
                m.object = c.argv[++i];
            else if (a == "-MF" && more)
                m.depfile = c.argv[++i];
            else if ((a == "-MT" || a == "-MQ") && more)
                m.target = c.argv[++i];
            else if (a != "-MD" && a != "-MMD") {
                // a prefix's fork takes no debug information, and one
                // file of its own
                if (a.rfind("-g", 0) == 0 && a != "-g0")
                    usable = false;
                if (a == "-include")
                    usable = false;
                common.push_back(a);
            }
        }
        if (!usable || m.object.empty() ||
            !(ends_with(m.source, ".cpp") || ends_with(m.source, ".cc") ||
              ends_with(m.source, ".cxx")))
            continue;
        if (m.target.empty())
            m.target = m.object;
        PrefixGroup &g = groups[common];
        g.common = common;
        g.members.push_back(std::move(m));
    }
    std::vector<PrefixGroup> out;
    for (auto &entry : groups) {
        PrefixGroup &g = entry.second;
        if (g.members.size() < 2 * kShared)
            continue;
        // per header: in how many sources, and the sum of its places
        Scanner scan(g.common);
        std::unordered_map<std::string, std::pair<size_t, size_t>> seen;
        for (const PrefixGroup::Member &m : g.members) {
            size_t place = 0;
            for (const std::string &path : scan.in_order(m.source)) {
                // (the compiler's own headers are in none of the compile's
                // directories, so none is here: they come in through the
                // project's)
                if (!is_header(path) ||
                    path.find(".vbuild-prefix-") != std::string::npos)
                    continue;
                auto &h = seen[path];
                h.first++;
                h.second += place++;
            }
        }
        std::vector<std::pair<double, std::string>> order;
        // (a header with no guard is included for what stands before it:
        // the prefix cannot give that)
        for (const auto &h : seen)
            if (h.second.first >= kShared && scan.guarded(h.first))
                order.emplace_back(
                    double(h.second.second) / double(h.second.first), h.first);
        if (order.empty())
            continue;
        std::sort(
            order.begin(), order.end(),
            [](const std::pair<double, std::string> &x,
               const std::pair<double, std::string> &y) { return x < y; });
        for (const auto &o : order)
            g.headers.push_back(o.second);
        std::string words;
        for (const std::string &a : g.common)
            words += a + '\n';
        g.header =
            ".vbuild-prefix-" + std::to_string(hash_command(words)) + ".h";
        out.push_back(std::move(g));
    }
    return out;
}

namespace
{

// What the compiler includes for the system headers the sources name: its
// own preprocessor says, with the group's options.  Each is asked alone, jobs
// at a time: one meant for another target stops its probe and is no part of
// this build.  Empty: the compiler answered for none.
std::vector<std::string> system_headers(const PrefixGroup &g,
                                        const std::set<std::string> &names,
                                        int jobs)
{
    std::vector<std::string> list(names.begin(), names.end());
    std::set<std::string> files;
    std::mutex mu;
    std::atomic<size_t> next{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < jobs && size_t(t) < list.size(); t++)
        threads.emplace_back([&, t] {
            std::string stem = g.header + ".system" + std::to_string(t);
            std::string probe = stem + ".cpp", deps = stem + ".d";
            for (size_t i = next++; i < list.size(); i = next++) {
                std::ofstream(probe, std::ios::binary)
                    << "#if __has_include(" << list[i] << ")\n#include "
                    << list[i] << "\n#endif\n";
                std::vector<std::string> argv = g.common, found;
                argv.insert(argv.end(), {"-M", "-MF", deps, probe});
                int fd = port::file_create((stem + ".log").c_str(), 0666);
                int status = compile_here(argv, fd);
                port::file_close(fd);
                if (status == 0 && read_depfile(deps, &found)) {
                    std::lock_guard<std::mutex> lock(mu);
                    for (const std::string &f : found)
                        if (f != probe)
                            files.insert(f);
                }
            }
            for (const std::string &f : {probe, deps, stem + ".log"})
                std::remove(f.c_str());
        });
    for (std::thread &t : threads)
        t.join();
    return std::vector<std::string>(files.begin(), files.end());
}

// system_headers' answer, kept while the names asked for are the same and
// none of the files is newer than it
std::vector<std::string>
cached_system_headers(const PrefixGroup &g, const std::set<std::string> &names,
                      int jobs)
{
    std::string asked, path = g.header + ".compiler-headers";
    for (const std::string &n : names)
        asked += n + ' ';
    std::vector<std::string> files;
    port::FileStat kept, now;
    std::ifstream in(path);
    std::string line;
    if (port::path_stat(path.c_str(), &kept) == 0 && std::getline(in, line) &&
        line == asked) {
        bool fresh = true;
        while (std::getline(in, line)) {
            fresh = fresh && port::path_stat(line.c_str(), &now) == 0 &&
                    !newer(now, kept);
            files.push_back(line);
        }
        if (fresh && !files.empty())
            return files;
    }
    files = system_headers(g, names, jobs);
    std::ofstream out(path, std::ios::trunc);
    out << asked << '\n';
    for (const std::string &f : files)
        out << f << '\n';
    return files;
}

// A prefix compile's dependencies name every header of the prefix.  Those the
// source does not reach by its own includes go, so that editing one rebuilds
// only the files that include it.
void narrow_depfile(const std::string &path, const std::string &target,
                    const std::set<std::string> &prefix,
                    const std::set<std::string> &reached,
                    const std::string &header)
{
    std::vector<std::string> deps;
    if (!read_depfile(path, &deps))
        return;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    auto escaped = [](const std::string &s) {
        std::string r;
        for (char c : s) {
            if (c == ' ' || c == '#')
                r += '\\';
            if (c == '$')
                r += '$';
            r += c;
        }
        return r;
    };
    out << escaped(target) << ':';
    for (const std::string &dep : deps) {
        std::string real = absolute_path(dep);
        if (real == header || (prefix.count(real) && !reached.count(real)))
            continue;
        out << " \\\n  " << escaped(dep);
    }
    out << '\n';
}

} // namespace

void run_prefix_group(PrefixGroup &g, int jobs, Verified &verified,
                      void (*done)(void *, size_t, bool, std::string),
                      void *context)
{
    // Who may use a prefix at all, before the work of making one.  The rest
    // are reported at once, so that they compile beside the batch.
    // (a compile that failed with the prefix is not tried again while its
    // fingerprint stands)
    Scanner scan(g.common);
    std::vector<size_t> may;
    for (size_t i = 0; i < g.members.size(); i++) {
        uint64_t now = scan.fingerprint(g.members[i].source);
        // VBUILD_COLD_PREFIX (an experiment): a compile that has never run
        // alone takes the prefix too; one that fails with it still runs its
        // own command
        const char *cold = std::getenv("VBUILD_COLD_PREFIX");
        if (now && (cold || verified.get(g.members[i].object) == now) &&
            verified.get("!" + g.members[i].object) != now)
            may.push_back(i);
        else
            done(context, i, false, std::string());
    }
    if (may.empty())
        return;
    name_thread("pfx", "build");
    if (!make_prefix(g, jobs)) {
        for (size_t i : may)
            done(context, i, false, std::string());
        return;
    }
    // what the prefix holds, and which compiles may use it
    std::set<std::string> prefix;
    scan.closure(g.header, &prefix);
    for (size_t i : may) {
        std::set<std::string> reached;
        scan.closure(g.members[i].source, &reached);
    }
    std::vector<std::string> system =
        cached_system_headers(g, scan.system_names(), jobs);
    if (system.empty() && !scan.system_names().empty()) {
        for (size_t i : may)
            done(context, i, false, std::string());
        return;
    }
    scan.read_system(system, g.header + ".compiler-words");
    prefix.erase(absolute_path(g.header));
    std::unordered_set<std::string> names = scan.identifiers(prefix);
    std::vector<size_t> use; // the members compiled with it, by job
    for (size_t i : may)
        if (!scan.redefines_before(g.members[i].source, prefix, names))
            use.push_back(i);
        else
            done(context, i, false, std::string());
    if (use.empty())
        return;
    std::string list = g.header + ".jobs";
    {
        std::ofstream f(list, std::ios::binary);
        for (size_t i : use) {
            const PrefixGroup::Member &m = g.members[i];
            f << m.source << '\x1f' << m.object << '\x1f' << m.depfile << '\x1f'
              << m.target << '\n';
        }
    }
    const PrefixGroup::Member &first = g.members[use[0]];
    if (const char *inproc = std::getenv("VBUILD_INPROCESS_PREFIX");
        inproc && inproc[0] && inproc[0] != '0') {
        std::vector<std::string> build_args(g.common.begin(), g.common.end());
        build_args.push_back("-fcxx-prefix-early");
        build_args.push_back("-fcxx-prefix-checked");
        build_args.push_back("-fcxx-prefix=" + g.header);
        build_args.push_back("-fsyntax-only");
        build_args.push_back(first.source);
        std::vector<char *> build_argv;
        build_argv.reserve(build_args.size());
        for (std::string &s : build_args)
            build_argv.push_back(s.data());
        CplusplusPrefix *built = nullptr;
        driver::Environment build_env = {};
        build_env.outfd = 1;
        build_env.errfd = 2;
        build_env.cxx_prefix_out = &built;
        int build_status = 1;
        {
            JobSlot slot;
            build_status = driver::job_run(static_cast<int>(build_argv.size()),
                                           build_argv.data(), &build_env);
        }
        if (!build_status && built) {
            std::atomic<size_t> next{0};
            std::mutex report_mu;
            size_t nthreads = std::min<size_t>(
                static_cast<size_t>(std::max(1, jobs)), use.size());
            std::vector<std::thread> workers;
            workers.reserve(nthreads);
            for (size_t t = 0; t < nthreads; t++) {
                workers.emplace_back([&]() {
                    for (;;) {
                        size_t idx = next.fetch_add(1);
                        if (idx >= use.size())
                            break;
                        const PrefixGroup::Member &m = g.members[use[idx]];
                        name_thread("p", m.object);
                        std::vector<std::string> args(g.common.begin(),
                                                      g.common.end());
                        args.push_back("-fcxx-prefix-early");
                        args.push_back("-fcxx-prefix-checked");
                        args.push_back("-fcxx-prefix=" + g.header);
                        if (!m.depfile.empty()) {
                            args.push_back("-MD");
                            args.push_back("-MF");
                            args.push_back(m.depfile);
                            if (!m.target.empty()) {
                                args.push_back("-MT");
                                args.push_back(m.target);
                            }
                        }
                        args.push_back("-c");
                        args.push_back(m.source);
                        args.push_back("-o");
                        args.push_back(m.object);
                        std::vector<char *> cargv;
                        cargv.reserve(args.size());
                        for (std::string &s : args)
                            cargv.push_back(s.data());
                        std::string log = m.object + ".vbuild-log";
                        int errfd = open(log.c_str(),
                                         O_WRONLY | O_CREAT | O_TRUNC, 0666);
                        driver::Environment env = {};
                        env.outfd = errfd >= 0 ? errfd : 1;
                        env.errfd = errfd >= 0 ? errfd : 2;
                        env.cxx_prefix = built;
                        int bad = 1;
                        {
                            JobSlot slot;
                            bad =
                                driver::job_run(static_cast<int>(cargv.size()),
                                                cargv.data(), &env);
                        }
                        if (errfd >= 0)
                            close(errfd);
                        std::lock_guard<std::mutex> lock(report_mu);
                        std::set<std::string> reached;
                        if (!bad && !m.depfile.empty() &&
                            scan.closure(m.source, &reached))
                            narrow_depfile(m.depfile, m.target, prefix, reached,
                                           absolute_path(g.header));
                        if (bad)
                            verified.set("!" + m.object,
                                         scan.fingerprint(m.source));
                        done(context, use[idx], !bad, slurp(log));
                        std::remove(log.c_str());
                    }
                });
            }
            for (std::thread &w : workers)
                w.join();
            cplusplus_prefix_destroy(built);
            return;
        }
        if (built)
            cplusplus_prefix_destroy(built);
    }
    std::vector<std::string> argv = {"/proc/self/exe", "--prefix-server", list,
                                     "-j", std::to_string(jobs)};
    argv.insert(argv.end(), g.common.begin(), g.common.end());
    // the project's templates are instantiated before the forks: a compile
    // that fails with that runs its own command
    argv.push_back("-fcxx-prefix-early");
    argv.push_back("-fcxx-prefix-checked");
    // a depfile asked for here, so the preprocessor keeps the dependencies
    argv.insert(argv.end(),
                {"-MD", "-MF", g.header + ".d", "-fcxx-prefix=" + g.header,
                 "-c", first.source, "-o", g.header + ".o"});
    int fds[2];
    if (pipe2(fds, port::OPEN_CLOEXEC) != 0)
        return;
    pid_t pid = spawn(argv, fds[1], 2);
    port::file_close(fds[1]);
    FILE *from = fdopen(fds[0], "r");
    char line[128];
    while (pid >= 0 && from && std::fgets(line, sizeof line, from)) {
        unsigned long i = 0;
        int bad = 1;
        if (std::sscanf(line, "done %lu %d", &i, &bad) != 2 || i >= use.size())
            continue;
        const PrefixGroup::Member &m = g.members[use[i]];
        std::set<std::string> reached;
        // an include by a macro: every header stays a dependency
        if (!bad && !m.depfile.empty() && scan.closure(m.source, &reached))
            narrow_depfile(m.depfile, m.target, prefix, reached,
                           absolute_path(g.header));
        std::string log = m.object + ".vbuild-log";
        if (bad)
            verified.set("!" + m.object, scan.fingerprint(m.source));
        done(context, use[i], !bad, slurp(log));
        if (!bad)
            std::remove(log.c_str());
    }
    if (from)
        std::fclose(from);
    int status = 0;
    if (pid >= 0)
        waitpid(pid, &status, 0);
}

} // namespace vbuild
