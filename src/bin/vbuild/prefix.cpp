// Shared prefixes (doc/PLAN-build.md): C++ compiles with the same options
// fork from one process that has analysed the headers they share
// (server.cpp).  Which headers: those enough of them depended on
// in the last build, from the log; a first build has none.
#include "vbuild.h"

#include "scan.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>
#include <unordered_set>

#include <elf.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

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
    char *p = realpath(path.c_str(), nullptr);
    if (!p)
        return std::string();
    std::string out = p;
    std::free(p);
    return out;
}

// starts argv with its output to OUT and ERR; the process, or -1
pid_t spawn(const std::vector<std::string> &argv, int out, int err)
{
    std::vector<char *> a;
    for (const std::string &s : argv)
        a.push_back(const_cast<char *>(s.c_str()));
    a.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, out, 1);
    posix_spawn_file_actions_adddup2(&fa, err, 2);
    pid_t pid = -1;
    if (posix_spawnp(&pid, a[0], &fa, nullptr, a.data(), environ) != 0)
        pid = -1;
    posix_spawn_file_actions_destroy(&fa);
    return pid;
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
    argv.insert(argv.end(), {"-c", main, "-o", object});
    int fd = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    pid_t pid = spawn(argv, fd, fd);
    close(fd);
    int status = 1;
    if (pid < 0 || waitpid(pid, &status, 0) < 0)
        return false;
    *errors = slurp(log);
    return status == 0 && emits_nothing(object);
}

bool newer(const struct stat &a, const struct stat &b)
{
    return a.st_mtim.tv_sec > b.st_mtim.tv_sec ||
           (a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
            a.st_mtim.tv_nsec > b.st_mtim.tv_nsec);
}

// whether every header PREFIX includes is no newer than STAMP
bool unchanged_since(const std::string &prefix, const std::string &stamp)
{
    struct stat checked, now;
    std::ifstream f(prefix);
    if (!f || stat(stamp.c_str(), &checked) != 0)
        return false;
    std::string line;
    while (std::getline(f, line)) {
        size_t from = line.find('"'), to = line.rfind('"');
        if (from == std::string::npos || to <= from)
            return false;
        std::string header = line.substr(from + 1, to - from - 1);
        if (stat(header.c_str(), &now) != 0 || newer(now, checked))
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
    drop_unfit(g, jobs);
    if (g.headers.empty())
        return false;
    // what is left fails only in company
    for (int drops = 0; drops <= kDrops; drops++) {
        write_prefix(g.header, g.headers, g.headers.size());
        if (compiles(g, absolute(g.header), g.header, &errors)) {
            std::ofstream(found, std::ios::binary) << g.headers.size() << "\n";
            return true;
        }
        size_t bad = g.headers.size();
        std::string first;
        if (errors.find("error:") != std::string::npos)
            first = absolute(errors.substr(0, errors.find(':')));
        for (size_t i = 0; i < g.headers.size(); i++)
            if (g.headers[i] == first)
                bad = i;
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

std::vector<PrefixGroup> plan_prefixes(const std::vector<PrefixCompile> &all,
                                       const BuildLog &log)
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
    std::unordered_map<std::string, std::string> real; // dep -> absolute
    for (auto &entry : groups) {
        PrefixGroup &g = entry.second;
        if (g.members.size() < 2 * kShared)
            continue;
        // per header: in how many, and the sum of its places.  A log written
        // by a prefix build has the prefix itself and names a header both
        // ways it was spelled.
        std::unordered_map<std::string, std::pair<size_t, size_t>> seen;
        for (const PrefixGroup::Member &m : g.members) {
            auto it = log.entries.find(m.edge->outputs[0]->path);
            if (it == log.entries.end())
                continue;
            std::unordered_set<std::string> mine;
            size_t place = 0;
            for (const std::string &dep : it->second.deps) {
                if (!is_header(dep) ||
                    dep.find(".vbuild-prefix-") != std::string::npos)
                    continue;
                auto known = real.find(dep);
                if (known == real.end())
                    known = real.emplace(dep, absolute(dep)).first;
                const std::string &path = known->second;
                // the system's headers come in through the project's
                if (path.empty() || path.rfind("/usr/", 0) == 0 ||
                    !mine.insert(path).second)
                    continue;
                auto &h = seen[path];
                h.first++;
                h.second += place++;
            }
        }
        std::vector<std::pair<double, std::string>> order;
        for (const auto &h : seen)
            if (h.second.first >= kShared)
                order.emplace_back(
                    double(h.second.second) / double(h.second.first), h.first);
        if (order.empty())
            continue;
        std::sort(order.begin(), order.end());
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

void run_prefix_group(PrefixGroup &g, int jobs,
                      void (*done)(void *, size_t, bool, std::string),
                      void *context)
{
    // Who may use a prefix at all, before the work of making one.  The rest
    // are reported at once, so that they compile beside the batch.
    const Verified verified;
    Scanner scan(g.common);
    std::vector<size_t> may;
    for (size_t i = 0; i < g.members.size(); i++) {
        uint64_t now = scan.fingerprint(g.members[i].source);
        if (now && verified.get(g.members[i].object) == now)
            may.push_back(i);
        else
            done(context, i, false, std::string());
    }
    if (may.empty())
        return;
    if (!make_prefix(g, jobs)) {
        for (size_t i : may)
            done(context, i, false, std::string());
        return;
    }
    // what the prefix holds, and which compiles may use it
    std::set<std::string> prefix;
    scan.closure(g.header, &prefix);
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
    std::vector<std::string> argv = {"/proc/self/exe", "--prefix-server", list,
                                     "-j", std::to_string(jobs)};
    argv.insert(argv.end(), g.common.begin(), g.common.end());
    const PrefixGroup::Member &first = g.members[use[0]];
    // the project's templates are instantiated before the forks: a compile
    // that fails with that runs its own command
    argv.push_back("-fcxx-prefix-early");
    // a depfile asked for here, so the preprocessor keeps the dependencies
    argv.insert(argv.end(),
                {"-MD", "-MF", g.header + ".d", "-fcxx-prefix=" + g.header,
                 "-c", first.source, "-o", g.header + ".o"});
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0)
        return;
    pid_t pid = spawn(argv, fds[1], 2);
    close(fds[1]);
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
        done(context, use[i], !bad, slurp(log));
        std::remove(log.c_str());
    }
    if (from)
        std::fclose(from);
    int status = 0;
    if (pid >= 0)
        waitpid(pid, &status, 0);
}

} // namespace vbuild
